// HttpStaticPages_test.cpp — issue #410 phase 1: the static HTML pages stream
// from flash instead of being copied.
//
// "/" (PD_HTML_0..7, ~116 KB), /setup/email (PD_HTML_8) and /setup/trunk
// (PD_HTML_9) used to be assembled into a std::string just to swap the CSRF
// marker for the session's token, then copied twice more by sendResponse. They
// now go out part by part via HttpServer::sendStaticHtml(). Three things are
// pinned here, and each would fail on its own kind of regression:
//
//   1. PRECONDITION: every page carries exactly ONE "__PD_CSRF__" marker. Both
//      the old find()/replace() and the streamer replace only the first; a
//      second marker would ship literally. A gate, not an assumption.
//   2. WIRE IDENTITY: for each page, anonymous and logged in, the streamed
//      response is byte-identical to what the old path produced -- the head
//      from buildResponseHead() itself (legacyHtmlHeadForTest), then the
//      assembled page with the first marker replaced. Also: Content-Length
//      equals the body actually sent, the token appears exactly once, and the
//      literal marker never does.
//   3. ZERO-COPY: serving a page allocates exactly as much as deriving its CSRF
//      token alone, on this thread (AllocGuard, tests/support/AllocCounter). The
//      token path still allocates small strings -- that is #410's request-side
//      phase -- but the page itself costs nothing. Mutation-checked: the old
//      assemble-and-copy code fails this on the count.
//
// central-phone: "/" left this scheme. It carries no marker any more (the page
// reads its token from /api/admin/status) and goes out as one gzip blob made
// at build time (index_html_gz.h), with an ETag and a 304 for a browser that
// holds it already. Its own tests are at the end of this file; the marker rules
// above now cover the two setup pages.

#include <gtest/gtest.h>

#include <string>
#include <string_view>
#include <thread>

#include "AdminAuth.hpp"
#include "AllocCounter.hpp"
#include "HttpServer.hpp"
#include "index_html.h"
#include "index_html_gz.h"

#if defined(_WIN32) || defined(_WIN64)
#include <WinSock2.h>
#else
#include <sys/socket.h>
#include <unistd.h>
#endif

#if !defined(_WIN32) && !defined(_WIN64)   // socketpair(): POSIX host only

namespace
{
	constexpr std::string_view kMarker = "__PD_CSRF__";

	struct Page { int id; const char* name; std::string (*assemble)(); };

	std::string assembleIndex()
	{
		std::string s;
		for (size_t i = 0; i < CGA_INDEX_HTML_PART_COUNT; ++i)
			s.append(CGA_INDEX_HTML_PARTS[i].data, CGA_INDEX_HTML_PARTS[i].size);
		return s;
	}
	std::string assembleEmail() { return std::string(PD_HTML_8, sizeof(PD_HTML_8) - 1); }
	std::string assembleTrunk() { return std::string(PD_HTML_9, sizeof(PD_HTML_9) - 1); }

	const Page kPages[] = {
		{ 8, "/setup/email", &assembleEmail },
		{ 9, "/setup/trunk", &assembleTrunk },
	};

	size_t countOf(std::string_view hay, std::string_view needle)
	{
		if (needle.empty()) return 0;
		size_t n = 0;
		for (size_t p = hay.find(needle); p != std::string_view::npos; p = hay.find(needle, p + needle.size())) ++n;
		return n;
	}

	// Serve one page on THIS thread into a socketpair, draining the other end
	// on a helper thread (a ~116 KB page exceeds the socket buffer, so a
	// synchronous read-after-write would deadlock). Returns what hit the wire.
	std::string serveAndCapture(HttpServer& server, int page, const std::string& cookie,
	                            std::string_view ifNoneMatch = {})
	{
		int sv[2];
		if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) != 0) { ADD_FAILURE() << "socketpair"; return {}; }
		std::string got;
		std::thread reader([&] {
			char buf[8192];
			for (;;)
			{
				const ssize_t n = ::recv(sv[1], buf, sizeof(buf), 0);
				if (n <= 0) break;
				got.append(buf, static_cast<size_t>(n));
			}
		});
		server.servePageForTest(sv[0], page, cookie, ifNoneMatch);
		::shutdown(sv[0], SHUT_WR);
		reader.join();
		::close(sv[0]);
		::close(sv[1]);
		return got;
	}

	// A real session, so the token is non-empty (an anonymous load substitutes
	// "" and would let a broken substitution pass unnoticed).
	std::string loggedInCookie()
	{
		EXPECT_TRUE(AdminAuth::setLoginCredential("admin", "realpassword123"));
		return "pd_session=" + AdminAuth::createSession();
	}

	class HttpStaticPages : public ::testing::Test
	{
	protected:
		void SetUp() override { AdminAuth::clearCredential(); }
		void TearDown() override { AdminAuth::clearCredential(); }
		// Never start()ed: only the per-page senders are exercised, on this thread.
		HttpServer server{"127.0.0.1", 28410, nullptr};
	};
}

TEST(HttpStaticPagesPrecondition, EveryPageCarriesExactlyOneCsrfMarker)
{
	for (const Page& p : kPages)
	{
		EXPECT_EQ(countOf(p.assemble(), kMarker), 1u)
			<< p.name << ": the streamer (like the old find/replace) substitutes only the "
			   "first marker, so a page needs exactly one";
	}
	// "/" carries none: it is the same for every visitor, so it can be cached.
	EXPECT_EQ(countOf(assembleIndex(), kMarker), 0u) << "the dashboard page must not carry the marker";
}

TEST_F(HttpStaticPages, StreamedPagesAreByteIdenticalToTheOldPath)
{
	for (const bool loggedIn : { false, true })
	{
		const std::string cookie = loggedIn ? loggedInCookie() : std::string();
		const std::string token  = server.csrfForTest(cookie);
		if (loggedIn) ASSERT_FALSE(token.empty()) << "a logged-in load must carry a real token";

		for (const Page& p : kPages)
		{
			std::string body = p.assemble();
			const size_t at = body.find(kMarker);
			ASSERT_NE(at, std::string::npos) << p.name;
			body.replace(at, kMarker.size(), token);
			const std::string expected = HttpServer::legacyHtmlHeadForTest(body.size()) + body;

			const std::string got = serveAndCapture(server, p.id, cookie);
			SCOPED_TRACE(std::string(p.name) + (loggedIn ? " (logged in)" : " (anonymous)"));
			EXPECT_EQ(got.size(), expected.size());
			EXPECT_TRUE(got == expected) << "streamed response differs from the old path's bytes";

			const size_t sep = got.find("\r\n\r\n");
			ASSERT_NE(sep, std::string::npos);
			const std::string_view sentBody = std::string_view(got).substr(sep + 4);
			EXPECT_NE(got.find("Content-Length: " + std::to_string(sentBody.size()) + "\r\n"), std::string::npos)
				<< "Content-Length must equal the body actually sent";
			EXPECT_EQ(countOf(sentBody, kMarker), 0u) << "a literal marker reached the client";
			if (loggedIn) EXPECT_EQ(countOf(sentBody, token), 1u) << "the token must appear exactly once";
		}
		if (loggedIn) AdminAuth::clearCredential();
	}
}

TEST_F(HttpStaticPages, ServingAPageAllocatesNothingBeyondItsToken)
{
	const std::string cookie = loggedInCookie();

	for (const Page& p : kPages)
	{
		// Warm-up: first-use allocations (session tables, iostream state) are not
		// the page's cost and must not skew the comparison.
		serveAndCapture(server, p.id, cookie);

		int sv[2];
		ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
		std::thread reader([&] { char b[8192]; while (::recv(sv[1], b, sizeof(b), 0) > 0) {} });

		AllocGuard pageGuard;
		server.servePageForTest(sv[0], p.id, cookie);
		const size_t pageAllocs = pageGuard.delta();

		AllocGuard tokenGuard;
		volatile size_t keep = server.csrfForTest(cookie).size();   // escapes: see AllocCounter.hpp
		(void)keep;
		const size_t tokenAllocs = tokenGuard.delta();

		::shutdown(sv[0], SHUT_WR);
		reader.join();
		::close(sv[0]);
		::close(sv[1]);

		EXPECT_GT(tokenAllocs, 0u) << p.name << ": sanity -- deriving a real session's token allocates today";
		EXPECT_EQ(pageAllocs, tokenAllocs)
			<< p.name << ": serving the page allocated " << pageAllocs << " times, deriving its token alone "
			<< tokenAllocs << " -- the difference is the page being copied";
	}
}

namespace
{
	const std::string_view kGz(reinterpret_cast<const char*>(PD_INDEX_GZ), sizeof(PD_INDEX_GZ));
	const std::string kEtag = std::string("\"") + PD_INDEX_GZ_ETAG + "\"";

	std::string headOf(const std::string& got)
	{
		const size_t sep = got.find("\r\n\r\n");
		return sep == std::string::npos ? got : got.substr(0, sep + 2);
	}
}

TEST_F(HttpStaticPages, TheDashboardIsOneCacheableGzipBlobWithAnEtag)
{
	ASSERT_GE(kGz.size(), 18u);
	EXPECT_EQ(static_cast<unsigned char>(kGz[0]), 0x1fu);
	EXPECT_EQ(static_cast<unsigned char>(kGz[1]), 0x8bu);
	EXPECT_LT(kGz.size(), assembleIndex().size() / 2) << "the blob should be well under half the page";

	for (const bool loggedIn : { false, true })
	{
		SCOPED_TRACE(loggedIn ? "logged in" : "anonymous");
		const std::string cookie = loggedIn ? loggedInCookie() : std::string();
		const std::string got = serveAndCapture(server, 0, cookie);
		const std::string head = headOf(got);
		EXPECT_EQ(head.rfind("HTTP/1.1 200 OK\r\n", 0), 0u);
		EXPECT_NE(head.find("Content-Encoding: gzip\r\n"), std::string::npos);
		EXPECT_NE(head.find("ETag: " + kEtag + "\r\n"), std::string::npos);
		EXPECT_NE(head.find("Cache-Control: no-cache\r\n"), std::string::npos);
		EXPECT_EQ(head.find("no-store"), std::string::npos) << "no-store would forbid the 304 path";
		EXPECT_NE(head.find("Content-Security-Policy: "), std::string::npos) << "the security headers stay";
		EXPECT_NE(head.find("Content-Length: " + std::to_string(kGz.size()) + "\r\n"), std::string::npos);
		EXPECT_TRUE(got.substr(head.size() + 2) == kGz) << "the body is the build's blob, byte for byte";
		if (loggedIn) AdminAuth::clearCredential();
	}
}

TEST_F(HttpStaticPages, AMatchingIfNoneMatchGetsABodiless304)
{
	for (const std::string& inm : { kEtag, "W/\"x\", " + kEtag, std::string("*") })
	{
		SCOPED_TRACE(inm);
		const std::string got = serveAndCapture(server, 0, "", inm);
		EXPECT_EQ(got.rfind("HTTP/1.1 304 Not Modified\r\n", 0), 0u);
		EXPECT_NE(got.find("ETag: " + kEtag + "\r\n"), std::string::npos);
		EXPECT_NE(got.find("Content-Length: 0\r\n"), std::string::npos);
		EXPECT_EQ(got.size(), headOf(got).size() + 2) << "a 304 has no body";
	}
	const std::string stale = serveAndCapture(server, 0, "", "\"0000000000000000\"");
	EXPECT_EQ(stale.rfind("HTTP/1.1 200 OK\r\n", 0), 0u) << "another build's ETag gets the page";
}

TEST_F(HttpStaticPages, ServingTheDashboardAllocatesNothing)
{
	const std::string cookie = loggedInCookie();
	serveAndCapture(server, 0, cookie);   // warm-up, as above
	int sv[2];
	ASSERT_EQ(::socketpair(AF_UNIX, SOCK_STREAM, 0, sv), 0);
	std::thread reader([&] { char b[8192]; while (::recv(sv[1], b, sizeof(b), 0) > 0) {} });
	AllocGuard guard;
	server.servePageForTest(sv[0], 0, cookie);
	const size_t allocs = guard.delta();
	::shutdown(sv[0], SHUT_WR);
	reader.join();
	::close(sv[0]);
	::close(sv[1]);
	EXPECT_EQ(allocs, 0u) << "the page has no token to derive and is sent in place";
}

#endif   // POSIX host
