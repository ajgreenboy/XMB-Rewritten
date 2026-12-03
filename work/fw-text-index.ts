// fw-text-index.ts - index every English string in the firmware's RCO containers, for matching the
// native XMB's own UI text against the console's wording.
//   bun work/fw-text-index.ts [--flash <dev_flash>] [--out <file.json>]
// Read-only on dev_flash. The index is firmware text, so it is written under out/ (gitignored), never
// committed: the XMB reads these strings from the owner's own dev_flash at run time (Assets::text).
// Same container walk as rco-text-inspect.ts; a container without an English table is skipped.
import {inflateSync} from 'node:zlib';
import {readdirSync} from 'node:fs';
import {join} from 'node:path';
const arg=(k:string,d:string)=>{const i=process.argv.indexOf(k);return i>0?process.argv[i+1]:d;};
const flash=arg('--flash','C:/dev/rpcs3/bin/dev_flash'),out=arg('--out','out/fw-text/index.json');
const dir=join(flash,'vsh/resource');
const u32=(b:Buffer,p:number)=>b.readUInt32BE(p);
type Row={container:string;key:string;text:string};
function english(file:Buffer,container:string):Row[] {
  const tables=Buffer.concat([file.subarray(0,0xa4),inflateSync(file.subarray(0xb0,0xb0+u32(file,0xa4)))]);
  const textRoot=u32(file,0x18),labels=u32(file,0x40);
  if(!textRoot||!u32(file,0x38))return [];
  let chunk=u32(file,0x38),data:Buffer|undefined;
  for(let i=0;i<64;i++) {
    const lang=file.readUInt16BE(chunk),next=u32(file,chunk+4),packed=u32(file,chunk+8);
    if(lang===1){data=inflateSync(file.subarray(chunk+16,chunk+16+packed));break;}
    if(!next)break;chunk+=next;
  }
  if(!data)return [];
  const rows:Row[]=[];let at=textRoot+0x28;
  for(let i=0;i<u32(tables,textRoot+16);i++) {
    const info=at+0x28,lang=tables.readUInt16BE(info),format=tables.readUInt16BE(info+2),count=u32(tables,info+4);
    if(lang===1) {
      for(let j=0;j<count;j++) {
        const entry=info+8+j*12,label=labels+u32(tables,entry),length=u32(tables,entry+4),offset=u32(tables,entry+8);
        const key=tables.toString('utf8',label,tables.indexOf(0,label));
        const t=Buffer.from(data.subarray(offset,offset+length));if(format===1)t.swap16();
        const text=(format===1?t.toString('utf16le'):t.toString('utf8')).replace(/\0+$/,'');
        rows.push({container,key,text});
      }
      break;
    }
    const next=u32(tables,at+20);if(!next)break;at+=next;
  }
  return rows;
}
const all:Row[]=[];const skipped:string[]=[];
for(const f of readdirSync(dir).filter(f=>f.endsWith('.rco')).sort()) {
  try{const r=english(Buffer.from(await Bun.file(join(dir,f)).arrayBuffer()),f.replace(/\.rco$/,''));if(r.length)all.push(...r);else skipped.push(f);}
  catch(e){skipped.push(f+' ('+(e as Error).message+')');}
}
await Bun.write(out,JSON.stringify(all));
console.log(`${all.length} strings from ${new Set(all.map(r=>r.container)).size} containers -> ${out}; no English table: ${skipped.length}`);
