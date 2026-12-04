// CallerTxnAddress_test.cpp: a response to the caller's INVITE goes back to the address
// and port that INVITE came from (RFC 3261 s18.2.2, RFC 3581), not to the caller's
// registered address. Found on hardware with an iOS softphone that re-registers every
// second from a new UDP port: the callee's 200 OK went to the newest REGISTER port, the
// phone never ACKed it, kept playing ringback, and the callee hung up after Timer H.

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

#include "RequestsHandler.hpp"

#if defined(_WIN32) || defined(_WIN64)
#include <WinSock2.h>
#else
#include <arpa/inet.h>
#endif

namespace
{
	using SentList = std::vector<std::pair<sockaddr_in, std::shared_ptr<SipMessage>>>;

	sockaddr_in addrFor(const std::string& ip, int port)
	{
		sockaddr_in s{};
		s.sin_family = AF_INET;
		s.sin_addr.s_addr = inet_addr(ip.c_str());
		s.sin_port = htons(static_cast<uint16_t>(port));
		return s;
	}

	std::shared_ptr<SipMessage> makeRegister(const std::string& ext, const std::string& ip, int port,
		const std::string& callId)
	{
		std::string raw =
			"REGISTER sip:server SIP/2.0\r\n"
			"Via: SIP/2.0/UDP " + ip + ":5060;branch=z9hG4bKr" + callId + ";rport\r\n"
			"From: <sip:" + ext + "@server>;tag=rt" + callId + "\r\n"
			"To: <sip:" + ext + "@server>\r\n"
			"Call-ID: " + callId + "\r\n"
			"CSeq: 1 REGISTER\r\n"
			"Contact: <sip:" + ext + "@" + ip + ":5060>;expires=300\r\n"
			"Content-Length: 0\r\n\r\n";
		return RequestsHandler::getMessageFromPool(raw, addrFor(ip, port));
	}

	std::string sdp(const std::string& ip, int rtp)
	{
		return "v=0\r\no=- 0 0 IN IP4 " + ip + "\r\ns=-\r\nc=IN IP4 " + ip + "\r\nt=0 0\r\n"
			"m=audio " + std::to_string(rtp) + " RTP/AVP 0\r\na=rtpmap:0 PCMU/8000\r\n";
	}

	std::shared_ptr<SipMessage> makeInvite(const std::string& ip, int port)
	{
		const std::string body = sdp(ip, 10000);
		std::string raw =
			"INVITE sip:1001@server SIP/2.0\r\n"
			"Via: SIP/2.0/UDP " + ip + ":5060;branch=z9hG4bKct1;rport\r\n"
			"From: <sip:1002@server>;tag=ftct\r\n"
			"To: <sip:1001@server>\r\n"
			"Call-ID: ct-1\r\n"
			"CSeq: 1 INVITE\r\n"
			"Max-Forwards: 70\r\n"
			"Contact: <sip:1002@" + ip + ":5060>\r\n"
			"Content-Type: application/sdp\r\n"
			"Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
		return RequestsHandler::getMessageFromPool(raw, addrFor(ip, port));
	}

	std::shared_ptr<SipMessage> makeResponse(const std::string& status, const std::string& callerIp,
		const std::string& calleeIp, bool withSdp)
	{
		const std::string body = withSdp ? sdp(calleeIp, 20000) : std::string();
		std::string raw =
			"SIP/2.0 " + status + "\r\n"
			"Via: SIP/2.0/UDP " + callerIp + ":5060;branch=z9hG4bKct1;rport\r\n"
			"From: <sip:1002@server>;tag=ftct\r\n"
			"To: <sip:1001@server>;tag=btct\r\n"
			"Call-ID: ct-1\r\n"
			"CSeq: 1 INVITE\r\n"
			"Contact: <sip:1001@" + calleeIp + ":5060>\r\n" +
			(withSdp ? "Content-Type: application/sdp\r\n" : "") +
			"Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
		return RequestsHandler::getMessageFromPool(raw, addrFor(calleeIp, 5060));
	}

	bool sentTo(const SentList& sent, const sockaddr_in& addr, const std::string& needle)
	{
		for (const auto& [to, msg] : sent)
		{
			if (to.sin_addr.s_addr != addr.sin_addr.s_addr || to.sin_port != addr.sin_port) continue;
			if (msg && msg->toString().find(needle) != std::string::npos) return true;
		}
		return false;
	}
}

TEST(CallerTxnAddress, ResponsesToTheInviteGoToTheInviteSourcePortNotTheNewestRegisterPort)
{
	SentList sent;
	RequestsHandler handler("192.168.50.1", 5060,
		[&sent](const sockaddr_in& addr, std::shared_ptr<SipMessage> msg) {
			sent.emplace_back(addr, std::move(msg));
		});

	handler.handle(makeRegister("1001", "192.168.50.11", 5060, "reg-1001"));
	handler.handle(makeRegister("1002", "192.168.50.70", 58677, "reg-1002a"));
	handler.handle(makeInvite("192.168.50.70", 58677));
	// The phone re-registers from a new socket while the call rings.
	handler.handle(makeRegister("1002", "192.168.50.70", 64926, "reg-1002b"));

	const sockaddr_in inviteSrc = addrFor("192.168.50.70", 58677);
	const sockaddr_in newestReg = addrFor("192.168.50.70", 64926);

	sent.clear();
	handler.handle(makeResponse("180 Ringing", "192.168.50.70", "192.168.50.11", false));
	EXPECT_TRUE(sentTo(sent, inviteSrc, "180 Ringing"));
	EXPECT_FALSE(sentTo(sent, newestReg, "180 Ringing"));

	sent.clear();
	handler.handle(makeResponse("200 OK", "192.168.50.70", "192.168.50.11", true));
	EXPECT_TRUE(sentTo(sent, inviteSrc, "SIP/2.0 200 OK"));
	EXPECT_FALSE(sentTo(sent, newestReg, "SIP/2.0 200 OK"));
}

TEST(CallerTxnAddress, ACallerOnItsRegisteredSocketIsAnsweredThereAsBefore)
{
	SentList sent;
	RequestsHandler handler("192.168.50.1", 5060,
		[&sent](const sockaddr_in& addr, std::shared_ptr<SipMessage> msg) {
			sent.emplace_back(addr, std::move(msg));
		});

	handler.handle(makeRegister("1001", "192.168.50.11", 5060, "reg-1001"));
	handler.handle(makeRegister("1002", "192.168.50.70", 5060, "reg-1002"));
	handler.handle(makeInvite("192.168.50.70", 5060));

	sent.clear();
	handler.handle(makeResponse("200 OK", "192.168.50.70", "192.168.50.11", true));
	EXPECT_TRUE(sentTo(sent, addrFor("192.168.50.70", 5060), "SIP/2.0 200 OK"));
}
