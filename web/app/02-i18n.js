/* 02-i18n.js: language and theme.
   English is the source text of every section; Spanish comes from the I18N_ES table (01-lang-es.js).
   Text is translated where it is shown, by node, so no section script has to change: the first pass
   walks the page once, and a MutationObserver translates whatever the scripts write afterwards.
   A message a script builds from pieces ("Extension " + n + " deleted.") is matched by its fixed
   pieces (FRAG below). Switching back to English restores each node's original text.
   Elements with translate=no, and the console (.term), are never touched. */
var I18N={lang:"en"};
(function(){
 var D=window.I18N_ES||{};
 var LKEY="pd-lang",TKEY="pd-theme";
 var ATTRS=["title","placeholder","aria-label"];
 var orig=new WeakMap();
 /* pieces used inside longer text: a prefix ending in ": ", or an edge-spaced piece of 8+ characters
    (shorter ones such as " for " would turn half-matched English into a mix of both languages) */
 var FRAG=Object.keys(D).filter(k=>/\S:\s*$/.test(k)||(k.length>=8&&/^\s|\s$/.test(k))).sort((a,b)=>b.length-a.length);
 function own(k){
  return Object.prototype.hasOwnProperty.call(D,k);
 }
 function tr(s){
  if(own(s))return D[s];
  var m=/^(\s*)([\s\S]*?)(\s*)$/.exec(s);
  if(m[2]&&own(m[2]))return m[1]+D[m[2]]+m[3];
 var c=m[2].replace(/\s+/g," ");
 if(c!==m[2]){var r=tr(m[1]+c+m[3]);if(r!==null)return r;}
  if(!/[A-Za-z]{2}/.test(s))return null;
  var out=s,hit=false;
  FRAG.forEach(k=>{if(out.indexOf(k)>=0){out=out.split(k).join(D[k]);hit=true;}});
  return hit?out:null;
 }
 I18N.t=s=>(I18N.lang==="es"?(tr(s)||s):s);
 function skip(el){
  return el.closest&&el.closest("[translate=no],.term,script,style,textarea");
 }
 function textNode(n){
  var rec=orig.get(n),cur=n.nodeValue;
  if(rec&&cur===rec.es){if(I18N.lang!=="es")n.nodeValue=rec.en;return;}
  if(I18N.lang!=="es"||!cur||!/[A-Za-z]/.test(cur))return;
  if(n.parentNode&&skip(n.parentNode))return;
  var es=tr(cur);
  if(es!==null&&es!==cur){orig.set(n,{en:cur,es:es});n.nodeValue=es;}
 }
 function attrs(el){
  var rec=orig.get(el)||{};
  ATTRS.forEach(a=>{
   var cur=el.getAttribute(a);
   if(cur===null)return;
   var r=rec[a];
   if(r&&cur===r.es){if(I18N.lang!=="es")el.setAttribute(a,r.en);return;}
   if(I18N.lang!=="es")return;
   var es=tr(cur);
   if(es!==null&&es!==cur){rec[a]={en:cur,es:es};orig.set(el,rec);el.setAttribute(a,es);}});
 }
 function walk(root){
  if(root.nodeType===3){textNode(root);return;}
  if(root.nodeType!==1||skip(root))return;
  attrs(root);
  var w=document.createTreeWalker(root,NodeFilter.SHOW_ELEMENT|NodeFilter.SHOW_TEXT);
  var n;
  while((n=w.nextNode())){
   if(n.nodeType===3)textNode(n);
   else if(!skip(n))attrs(n);}
 }
 var obs=new MutationObserver(list=>{
  list.forEach(m=>{
   if(m.type==="characterData")textNode(m.target);
   else if(m.type==="attributes")attrs(m.target);
   else m.addedNodes.forEach(walk);});});
 function setLang(l,save){
  I18N.lang=l==="es"?"es":"en";
  document.documentElement.lang=I18N.lang;
  if(save)try{localStorage.setItem(LKEY,I18N.lang);}catch(e){}
  obs.disconnect();
  walk(document.body);
  var pn=" - "+(window.PD_PRODUCT||"Central Phone");
  document.title=I18N.t(document.title.split(pn)[0])+pn;
  obs.observe(document.body,{childList:true,subtree:true,characterData:true,attributes:true,attributeFilter:ATTRS});
  var b=$("lang-btn");
  if(b)b.textContent=I18N.lang==="es"?"EN":"ES";
 }
 function setTheme(t,save){
  document.documentElement.setAttribute("data-theme",t);
  if(save)try{localStorage.setItem(TKEY,t);}catch(e){}
 }
 var lang="en",theme="";
 try{lang=localStorage.getItem(LKEY)||"en";theme=localStorage.getItem(TKEY)||"";}catch(e){}
 var q=/[?&]lang=(en|es)/.exec(location.search);
 if(q){lang=q[1];try{localStorage.setItem(LKEY,lang);}catch(e){}}
 if(!theme)theme=window.matchMedia&&matchMedia("(prefers-color-scheme: dark)").matches?"dark":"light";
 setTheme(theme,false);
 setLang(lang,false);
 $("lang-btn").addEventListener("click",()=>setLang(I18N.lang==="es"?"en":"es",true));
 $("theme-btn").addEventListener("click",()=>setTheme(document.documentElement.getAttribute("data-theme")==="dark"?"light":"dark",true));
})();
