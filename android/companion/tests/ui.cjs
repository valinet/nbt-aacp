const assert = require('node:assert/strict')
const { chromium } = require('playwright-core')
const fs = require('node:fs')
const path = require('node:path')
const { pathToFileURL } = require('node:url')
const out = path.resolve(process.env.IMAGES || 'build/screens')
fs.mkdirSync(out, {recursive:true})
const config={type:'config',repo:'valinet/nbt-aacp',address:'169.254.199.99',preview:false}
const state={type:'status',route:'USB',running:'a',selected:'a',target:'b',aa:true,usb:'online',
  a:{health:'PROVEN',version:'2026.12.13.40'},b:{health:'READY',version:'2026.12.10.32'}}
const zip={type:'zip',version:'2026.12.14.48-be19f03d+CLEAN',files:28,bytes:5432100,checked:false}
const release={type:'available',version:'2026.12.14.48',size:2548432,notes:'Test release <b>not markup</b>'}
const progress={type:'progress',step:'files',count:17,total:28,bytes:3284000,size:zip.bytes,commit:false}
async function run(){
  const browser=await chromium.launch({executablePath:process.env.CHROMIUM||'/usr/bin/chromium',args:['--no-sandbox']})
  try{
    const page=await browser.newPage({viewport:{width:390,height:844},deviceScaleFactor:2,locale:'en-US',reducedMotion:'reduce'})
    const errors=[]
    page.on('pageerror',e=>{errors.push(e);console.error(e)})
    page.setDefaultTimeout(3500)
    await page.addInitScript(()=>{
      window.sent=[]
      window.Phone={send:(action,value)=>sent.push([action,value])}
    })
    const open=()=>page.goto(pathToFileURL(path.resolve('assets/index.html')).href)
    const emit=msg=>page.evaluate(msg=>window.receive(msg),msg)
    const click=id=>page.locator('[data-do="'+id+'"]:visible').first().click()
    const sent=async(action,value)=>assert.ok(await page.evaluate(([a,v])=>window.sent.some(([x,y])=>a===x&&(v===undefined||y===v)),[action,value]),'Bridge '+action)
    const has=async text=>assert.ok((await page.locator('body').innerText()).includes(text),'Missing '+text)
    const fits=async()=>assert.ok(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth),'horizontal overflow')
    const shot=async name=>{
      await fits()
      await page.evaluate(()=>scrollTo(0,0))
      await page.screenshot({path:path.join(out,name+'.png')})
    }
    await open();await sent('ready');await has('Connecting…')
    await emit(config);await emit(state);await has('Connected via USB')
    await has('Starts next');await has('Running now');await has('Proven')
    await shot('home')
    for(const mode of ['Wi-Fi','Ethernet']){
      await emit({...state,route:mode,aa:false});await has('Connected via '+mode);await has('Android Auto inactive')
    }
    await emit({type:'error',action:'refresh',code:'refresh',detail:'Timeout'})
    await has('Not connected');await click('help');await has('USB debugging');await click('close')
    await click('connect');await sent('connect');await emit(state)
    for(const [health,label] of Object.entries({EMPTY:'Empty',TESTING:'Testing',BROKEN:'Broken',READY:'Ready',PROVEN:'Proven'})){
      await emit({...state,b:{health,version:health==='EMPTY'?'':'2026.12.10.32'}})
      await has(label)
    }
    await emit(state)
    console.log('First launch, USB / Wi-Fi / Ethernet / offline, help and all slot states passed')
    await click('pick');await sent('pick','zip');await emit(zip)
    await has('Installing 2026.12.14.48 into Slot B.');await has('stays as your fallback');await has('Update is newer')
    await page.locator('main summary').last().click();await click('change');await has('overwrites the running slot')
    await page.locator('main summary').last().click();await click('change');await click('sums');await sent('pick','sums');await emit({...zip,checked:true})
    await has('ZIP checksum matched');await shot('review')
    await click('install');await sent('install',JSON.stringify({target:'b',version:zip.version,running:'a'}));await emit(progress);await has('17 of 28')
    await shot('progress')
    await emit({type:'error',action:'install',code:'install',detail:'Link dropped',commit:false})
    await has('Install interrupted');await click('retry');await emit(state)
    await has('into Slot B');await click('install');await emit({...progress,commit:true,step:'loader'})
    assert.ok(await page.locator('[data-do=cancel]').isDisabled())
    await emit({type:'done',target:'b',version:zip.version})
    await has('Update installed');await click('restart');await sent('restart')
    await emit({type:'restart',manual:false});await has('Reconnecting')
    await emit({...config,expected:'b',version:zip.version})
    const reboot={...state,bootVersion:zip.version,selected:'b',running:'b',target:'a',b:{version:zip.version,health:'TESTING'}}
    await emit({...reboot,bootVersion:'older'});await has('Waiting for Slot B')
    await emit(reboot);await has('Slot B is running');await has('Testing')
    await emit({...reboot,b:{...reboot.b,health:'PROVEN'}});await click('confirmed');await sent('confirmed')
    console.log('ZIP pick, summary, override, verification, progress, drop/retry, commit lock, restart and proof passed')
    await emit(state);await emit(release);await has('Update available')
    await shot('update')
    await page.locator('main summary').first().click()
    await has('<b>not markup</b>')
    assert.equal(await page.locator('pre b').count(),0)
    await click('download');await sent('download',release.version)
    await emit({type:'downloading',count:456789,total:release.size})
    await has('Downloading release')
    await emit({type:'error',action:'download',code:'download',detail:'SHA-256 does not match'})
    await has('download was deleted');await click('home');await click('download')
    await emit({...zip,checked:true});await has('ZIP checksum matched')
    await click('home')
    await emit({type:'unavailable',until:Date.now()+3600000,detail:'429'})
    await has('GitHub asked us to wait until')
    await emit({type:'unavailable',until:0,detail:'offline'});await has('Update check unavailable')
    await click('settings');await page.fill('#repo','test/fork');await page.check('#preview')
    await click('source');await sent('source',JSON.stringify({repo:'test/fork',preview:true}))
    console.log('Update available, plain notes, download, bad checksum, verified summary, offline, rate limit and fork passed')
    await emit(release);await page.selectOption('#lang','de');await has('Einstellungen')
    await page.selectOption('#theme','light');await click('home');await has('Läuft jetzt')
    await shot('german-light')
    await page.setViewportSize({width:844,height:390});await fits();await shot('landscape')
    await page.setViewportSize({width:320,height:650});await fits()
    await click('settings');await page.selectOption('#lang','en');await page.selectOption('#theme','dark')
    await click('home');await emit({...state,route:'Wi-Fi'});await click('more')
    await click('switch');await click('yes-switch');await sent('switch','b')
    await emit({type:'complete',action:'switch'});await emit({...state,route:'Wi-Fi'})
    await click('more');await click('uninstall');await click('yes-uninstall')
    assert.ok(!await page.evaluate(()=>sent.some(([x])=>x==='uninstall')))
    await click('yes-remove');await sent('uninstall')
    await emit({type:'error',action:'refresh',code:'changed',detail:'changed'})
    await has('SSH host key changed')
    assert.deepEqual(errors,[])
    console.log('German, light / dark, landscape, narrow phone, slot switch, double confirmation and changed key passed')
  }finally{await browser.close()}
}
run().catch(e=>{console.error(e);process.exitCode=1})
