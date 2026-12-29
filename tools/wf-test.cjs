// Temporary loopback HTTP adapter. Real browser UI and compiled storage.c.
// The ESP Wi-Fi, authentication layer and SDMMC driver are not exercised here.
const {chromium}=require('playwright'),fs=require('fs'),path=require('path'),http=require('http')
const {spawnSync}=require('child_process'),assert=require('assert').strict
const cwd=fs.mkdtempSync(path.resolve('local/wf-card-')),exe=path.resolve('local/wf.exe')
const card=path.join(cwd,'card'),file=p=>path.join(card,p)
fs.mkdirSync(file('Music'),{recursive:true})
const html=fs.readFileSync('transfer/index.html')
const csp=fs.readFileSync('transfer/http.c','utf8').match(/"Content-Security-Policy","([^"]+)"/)[1]
function call(op,dest,body=Buffer.alloc(0),h={}){
 let r=spawnSync(exe,[op,dest,h['x-to']||'/',body.length,h['x-at']||0,h['x-size']||0,h['x-crc']||0,h['x-replace']||0].map(String),{cwd,input:body,maxBuffer:8*1024*1024,windowsHide:true})
 assert.equal(r.status,0,r.stderr?.toString())
 return [Number(r.stderr.toString()),r.stdout]
}
let download,puts=0,gate,signal
const server=http.createServer(async(req,res)=>{
 const h=req.headers,op=h['x-op'],p=h['x-path']
 function reply(code,data){res.statusCode=code;res.end(data)}
 if(req.url==='/'){res.setHeader('Content-Security-Policy',csp);res.setHeader('Content-Type','text/html; charset=utf-8');return reply(200,html)}
 if(req.url==='/download?stub'){res.setHeader('Content-Disposition','attachment');return reply(...call('get',download))}
 if(req.url!=='/api')return reply(404)
 if(op==='login')return reply(h['x-key']==='12345678'?200:403,'test')
 if(h['x-key']!=='test')return reply(403)
 if(op==='space')return reply(200,'61000000000 50000000000')
 if(op==='ticket'){download=p;return reply(200,'stub')}
 let parts=[];for await(let b of req)parts.push(b)
 if(op==='put'){puts++;if(signal){signal();signal=null;await gate}}
 reply(...call(op,p,Buffer.concat(parts),h))
})
async function run(){
 for(let bad of ['/%2e%2e/x','/foo%00y','/a//b','/C%3a/x','/%C0%80','/x%5cy','/a./b','/a/','/.wf-part-file','/a%','/a%ff','/%ed%a0%80','/file~1'])assert.equal(call('list',bad)[0],400,bad)
 assert.equal(call('delete','/')[0],400)
 fs.writeFileSync(file('Music/alpha.wav'),'original')
 let h={'x-size':3,'x-replace':1}
 assert.equal(call('put','/Music/alpha.wav',Buffer.from('abc'),h)[0],200)
 assert.equal(call('finish','/Music/alpha.wav',undefined,h)[0],422)
 assert.equal(fs.readFileSync(file('Music/alpha.wav'),'utf8'),'original')
 assert.equal(call('put','/Music/alpha.wav',Buffer.from('a'),{...h,'x-at':1})[0],409)
 assert.equal(call('finish','/Music/alpha.wav',undefined,{...h,'x-crc':891568578})[0],200)
 assert.equal(fs.readFileSync(file('Music/alpha.wav'),'utf8'),'abc')
 assert.equal(call('delete','/Music')[0],409)
 console.log('PASS storage path checks, bad offsets, CRC mismatch, verified replacement, nonempty directory')
 await new Promise(r=>server.listen(0,'127.0.0.1',r))
 const browser=await chromium.launch({executablePath:process.env.WF_CHROME||'C:/Program Files/Google/Chrome/Application/chrome.exe',headless:true})
 try{
  for(const width of [1250,390]){
   let p=await browser.newPage({viewport:{width,height:844},isMobile:width===390,hasTouch:width===390})
   p.setDefaultTimeout(8500)
   let errors=[],answer=''
   p.on('pageerror',e=>errors.push(e.message))
   p.on('dialog',d=>d.accept(answer))
   const click=t=>p.getByRole('button',{name:t,exact:true}).first().click()
   const check=async()=>assert(await p.evaluate(()=>document.documentElement.scrollWidth<=innerWidth))
   try{
    await p.goto('http://127.0.0.1:'+server.address().port)
    await p.fill('#pin','12345678');await click('连接');await click('Music')
    const data=Buffer.alloc(1357123,width%256),name='测试 '+width+' [A] #1.wav'
    let resume,started=new Promise(r=>signal=r);gate=new Promise(r=>resume=r)
    await p.setInputFiles('#pick',{name,mimeType:'audio/wav',buffer:data})
    await p.waitForSelector('#meter:not([hidden])')
    await started;await click('暂停');resume();await click('继续')
    await p.getByText(name,{exact:true}).first().waitFor()
    assert.deepEqual(fs.readFileSync(file('Music/'+name)),data)
    await check()
    await click(name);let promise=p.waitForEvent('download');await click('下载')
    let d=await promise;assert.deepEqual(fs.readFileSync(await d.path()),data)
    let renamed='新名'+width+'.mp3'
    await click(name);answer=renamed;await click('重命名');await click('歌单');await click('新建歌单')
    await p.fill('[aria-label="歌单名称"]','歌单'+width)
    await p.locator('.columns button').filter({hasText:'alpha.wav'}).click()
    await p.locator('.columns button').filter({hasText:renamed}).click()
    await p.locator('[title="上移"]').nth(1).click()
    await check();await click('保存')
    await click('歌单'+width)
    assert.equal(fs.readFileSync(file('Playlists/歌单'+width+'.m3u8'),'utf8'),'#EXTM3U\n../Music/'+renamed+'\n../Music/alpha.wav\n')
    await p.locator('[title="移出歌单"]').first().click();await click('保存')
    await p.getByText('已保存',{exact:false}).waitFor()
    await click('文件');await click(renamed);await click('删除')
    await p.getByText(renamed,{exact:true}).first().waitFor({state:'hidden'})
    assert(!fs.existsSync(file('Music/'+renamed)))
    let folder=path.join(cwd,'Album'+width)
    fs.mkdirSync(folder);fs.writeFileSync(path.join(folder,'cover.jpg'),'image fixture')
    await p.setInputFiles('#folder',folder);await click('Album'+width)
    await p.getByText('cover.jpg',{exact:true}).waitFor()
    await check();assert.deepEqual(errors,[])
    console.log('PASS',width,'login, upload, resume, download, rename, playlist add/order/reopen/edit, delete, folder, no overflow')
   }catch(e){console.log(errors,(await p.locator('body').innerText()).slice(-430));throw e}
   finally{await p.close()}
  }
  console.log('PASS',puts,'chunks')
 }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1}).finally(()=>server.closeAllConnections?.()||server.close())
