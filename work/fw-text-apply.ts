// fw-text-apply.ts - rewrite exact-match UI literals into Assets::text lookups (firmware wording, our literal kept as fallback).
//   bun work/fw-text-apply.ts <file.cpp>... [--dry] [--overrides work/fw-text-overrides.txt]
// Reads the pristine file from git HEAD so it is re-runnable; line numbers never shift (single-line edits only).
// Override lines: "file:line skip" | "file:line acc=<accessor>" | "file:line c=<container>".
import {readFileSync} from 'node:fs';
import {execFileSync} from 'node:child_process';
const args=process.argv.slice(2);const dry=args.includes('--dry');
const ovPath=(i=>i>=0?args[i+1]:'work/fw-text-overrides.txt')(args.indexOf('--overrides'));
const files=args.filter((a,i)=>!a.startsWith('--')&&args[i-1]!=='--overrides');
const norm=(s:string)=>s.replace(/\\n|\n/g,' ').replace(/[™®]/g,'').replace(/\s+/g,' ').trim().replace(/[.。]$/,'');
type Row={container:string;key:string;text:string};
const index:Row[]=JSON.parse(readFileSync('out/fw-text/index.json','utf8'));
const byText=new Map<string,Row[]>();for(const r of index){const n=norm(r.text);if(n)(byText.get(n)??byText.set(n,[]).get(n)!).push(r);}
const prio=['explore_plugin_full','explore_category_sysconf','explore_category_game','explore_category_music','explore_category_video','explore_category_photo','explore_category_network','explore_category_psn','explore_category_friend','explore_category_user','sysconf_plugin','system_plugin','xmb_plugin','msgdialog_plugin','game_ext_plugin','category_setting_plugin'];
const ov=new Map<string,string[]>();
try{for(const l of readFileSync(ovPath,'utf8').split(/\r?\n/)){const m=l.match(/^(\S+:\d+)\s+(.+)$/);if(m)(ov.get(m[1])??ov.set(m[1],[]).get(m[1])!).push(m[2].trim());}}catch{}
const match=readFileSync('out/fw-text/match.md','utf8').split('\n').filter(l=>l.includes('| exact |'));
const phs=(s:string)=>(s.match(/%\d/g)??[]).sort().join();
const unesc=(s:string)=>s.replace(/\\\|/g,'|');
const cmp=/(==|!=)\s*$|^\s*(==|!=)|\.(contains|value|compare|startsWith|endsWith|indexOf|removeAll|remove|insert|take|count|key)\(\s*$|\[\s*$|^\s*\]|\bcase\s*$|\.(replace)\(\s*$/;
// The Assets accessor in scope at a line: the nearest column-0 function head decides (Shell::/View:: members use
// assets_; a free function that takes Assets& uses that parameter name); anything else has none.
function accessorFor(lines:string[],i:number):string|undefined{
  for(let j=i;j>=0;j--){const l=lines[j];
    if(/^[A-Za-z_~]/.test(l)&&l.includes("(")&&!/;\s*$/.test(l)&&!/^(namespace|struct|class|enum|using|template|static const|constexpr|const |#)/.test(l)){
      const sig=lines.slice(j,j+5).join(" ").split("{")[0];
      if(/\b(Shell|View)::/.test(sig))return "assets_";
      const m=sig.match(/Assets&\s+(\w+)/);if(m)return m[1];
      return undefined;}
  }
  return undefined;}
const allSrc=new Map<string,{text:string;lines:string[]}>();
for(const of of execFileSync('git',['ls-files','native-xmb/src'],{encoding:'utf8'}).split(String.fromCharCode(10)).filter(x=>/.(cpp|h)$/.test(x))){const t=execFileSync('git',['show','HEAD:'+of],{maxBuffer:1<<28}).toString('utf8');allSrc.set(of.replace('native-xmb/src/',''),{text:t,lines:t.split(String.fromCharCode(10))});}
let total=0;const report:string[]=[];
for(const f of files){
  const raw=execFileSync('git',['show','HEAD:native-xmb/src/'+f],{maxBuffer:1<<28}).toString('utf8');
  const lines=raw.split('\n'); // keep trailing \r in each line
  const rows=match.filter(l=>l.startsWith('| '+f+':')).map(l=>{const c=l.split(/ \| /);return {ln:+c[0].split(':')[1],ours:unesc(c[2])};});
  const seen=new Set<string>();let n=0;let usedGlobal=false;
  for(const {ln,ours} of rows){
    const k=ln+'\0'+ours;if(seen.has(k))continue;seen.add(k);
    const id=`${f}:${ln}`;const o=ov.get(id)??[];
    const skip=(why:string)=>{report.push(`SKIP ${id} [${ours.slice(0,40)}] ${why}`);};
    if(o.includes('skip'))continue;
    const line=lines[ln-1];if(line===undefined){skip('no line');continue;}
    const lit='"'+ours+'"';
    const L=lit.replace(/[.*+?^${}()|[\]\\]/g,'\\$&');
    const re=new RegExp('(?:((?:[A-Za-z_]+::)*tr\\(|QStringLiteral\\(|QLatin1String\\()'+L+'\\)|'+L+')','g');
    const ms=[...line.matchAll(re)];
    if(!ms.length){skip('literal not found');continue;}
    // text candidates
    const fw=(byText.get(norm(ours))??[]).filter(r=>/^msg_/.test(r.key));
    if(!fw.length){skip('no msg_ key');continue;}
    const hasNl=(s:string)=>/\\n|\n/.test(s);
    const fw2=fw.filter(r=>hasNl(r.text)===hasNl(ours)&&phs(r.text)===phs(ours)&&!r.text.includes('%%')&&!ours.includes('%%'));
    if(!fw2.length){skip('newline/placeholder mismatch');continue;}
    // context hint: containers named near the line
    const win=lines.slice(Math.max(0,ln-45),ln+10).join('\n');
    let cs=o.find(x=>x.startsWith('c='))?.slice(2);
    let pick:Row|undefined;
    if(cs)pick=fw2.find(r=>r.container===cs);
    if(!pick){
      const near=fw2.filter(r=>win.includes('"'+r.container+'"'));
      const rank=(r:Row)=>{const p=prio.indexOf(r.container);return p<0?99:p;};
      const pool=near.length?near:fw2;
      const slug='msg_'+norm(ours).toLowerCase().replace(/[^a-z0-9]+/g,'_').replace(/^_|_$/g,'');
      const sr=(r:Row)=>(r.key===slug||r.key.startsWith(slug+'_')?0:1);
      pool.sort((a,b)=>sr(a)-sr(b)||rank(a)-rank(b)||(/(_f|\d)$/.test(a.key)?1:0)-(/(_f|\d)$/.test(b.key)?1:0)||a.key.length-b.key.length);
      pick=pool[0];
    }
    if(!pick){skip('no pick');continue;}
    // already firmware-backed on this line?
    const idx=ms[0].index!;
    if(/(->|\.)$/.test(line.slice(0,idx))){skip('member-qualified tr(): accessor differs');continue;}
    const before=line.slice(Math.max(0,idx-90),idx);
    if(/"msg_[a-z0-9_]+"\s*,\s*$/.test(before)){skip('already backed');continue;}
    {const pre=line.slice(0,idx);const cm=pre.search(/(^|[^:"])\/\/|\/\*/);if(cm>=0&&(pre.slice(0,cm).split('"').length-1)%2===0){skip("in a comment");continue;}}
    if(/QJson(Object|Value|Array)|\breport\[/.test(line)){skip('JSON report/test seam');continue;}
    if(/_explanation"/.test(line)||/_explanation"/.test(lines[ln-2]??'')){skip('RowSpec table row (title already read by key)');continue;}
    if(/(fromLatin1|fromUtf8)\(\s*$/.test(before)){skip('const char* context');continue;}
    if(/\b(text|su|ft|sysconf|firmware|friendText|galleryText)\(\s*[^()]*,\s*$/.test(before)){skip('already backed (lambda with key)');continue;}
    // comparison use on this line or elsewhere (the same literal compared, looked up or used as a key)
    let bad="";
    const looksLikeCompare=(l:string,m:RegExpMatchArray)=>{const b0=l.slice(Math.max(0,m.index!-34),m.index!),a0=l.slice(m.index!+m[0].length,m.index!+m[0].length+16);
      return cmp.test(b0)||cmp.test(a0)||/^s*[,)]?s*(==|!=)/.test(a0)||(/{s*$/.test(b0)&&/^s*,s*{/.test(a0));};
    const re2=()=>new RegExp(re.source,"g");
    for(const m of line.matchAll(re2()))if(looksLikeCompare(line,m))bad="compared here";
    if(!bad)for(const [of,ol] of allSrc){if(of===f||bad)continue;if(!ol.text.includes(lit))continue;ol.lines.forEach((l,i)=>{if(bad||!l.includes(lit))return;for(const m of l.matchAll(re2()))if(looksLikeCompare(l,m)){bad="key/compare use in "+of+":"+(i+1);break;}});}
    if(!bad)lines.forEach((l,i)=>{if(i===ln-1||bad)return;for(const m of l.matchAll(re2()))if(looksLikeCompare(l,m)){bad="key/compare use at line "+(i+1);break;}});
    if(bad){skip(bad);continue;}
    // static initialiser: a static/constexpr declaration within 60 lines whose statement is still open
    let st=false;
    for(let i=ln-1;i>=Math.max(0,ln-60)&&!st;i--){
      const l=lines[i];
      if(/\bstatic\b[^;(]*(=|\{)|\bconstexpr\b|\bstatic const\b/.test(l)&&!/^\s*(static\s+)?(inline\s+)?[\w:<>&*\s]+\([^)]*\)\s*(const)?\s*\{?\s*$/.test(l)){
        const stmt=(lines.slice(i,ln-1).join('\n')+'\n'+line.slice(0,idx)).replace(/"(?:[^"\\]|\\.)*"/g,'""');
        if(!stmt.includes(';')||(i===ln-1&&!/;/.test(stmt.slice(stmt.indexOf('static')))))st=true;
      }
      if(i<ln-1&&/^\S/.test(l)&&!/^\s/.test(l))break; // column-0 line = function boundary
    }
    if(st){skip('static initialiser');continue;}
    const acc=(o.find(x=>x.startsWith('acc='))?.slice(4))??accessorFor(lines,ln-1);
    const GL=!acc;
    
    if(GL)usedGlobal=true;
    let newLine=line.replace(re,m0=>GL?`xmb::firmwareText("${pick!.container}","${pick!.key}",${m0})`:`${acc}.text("${pick!.container}","${pick!.key}",${m0})`);
    // QStringLiteral(")..") with matched close paren: pre and close both set, already whole expr
    if(newLine===line){skip('no change');continue;}
    lines[ln-1]=newLine;n++;
    report.push(`CONV ${id} ${pick.container}:${pick.key} <- ${ours.slice(0,50)}`);
  }
  if(usedGlobal&&!lines.some(l=>/#include\s+"firmware_text\.h"/.test(l))){const at=lines.findIndex(l=>/^#include\s+"/.test(l));if(at>=0)lines.splice(at+1,0,'#include "firmware_text.h"'+(lines[at].endsWith('\r')?'\r':''));}
  if(n&&!usedGlobal&&!lines.some(l=>/#include\s+"assets\.h"/.test(l))){
    const at=lines.findIndex(l=>/^#include\s+"/.test(l));
    if(at>=0)lines.splice(at+1,0,'#include "assets.h"'+(lines[at].endsWith('\r')?'\r':''));
  }
  total+=n;
  if(!dry){const cur=await Bun.file('native-xmb/src/'+f).text();const eol=cur.includes('\r\n')?'\r\n':'\n';await Bun.write('native-xmb/src/'+f,lines.map(l=>l.replace(/\r$/,'')).join(eol));}
  console.log(`${f}: ${n} converted of ${seen.size}`);
}
await Bun.write('out/fw-text/apply-report.txt',report.join('\n'));
console.log('total',total);
