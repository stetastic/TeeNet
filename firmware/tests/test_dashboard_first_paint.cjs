const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {webkit,chromium,devices}=require('playwright');

const source=path.resolve(__dirname,'../main');
const origin='http://dashboard.test';
const policy="default-src 'self'; script-src 'self'; style-src 'self' 'unsafe-inline'; connect-src 'self'; img-src 'self' data:; frame-ancestors 'none'; base-uri 'none'";

async function check(browser,hash,initialPage){
  const context=await browser.newContext({...devices['iPhone 13'],viewport:{width:375,height:760}});
  let release;
  const pendingDashboard=new Promise(resolve=>{release=resolve;});
  try{
    await context.route('**/*',async route=>{
      const url=new URL(route.request().url());
      const file=path.resolve(source,url.pathname.slice(1)||'dashboard.html');
      if(url.origin!==origin||!file.startsWith(source+path.sep))return route.abort();
      if(url.pathname==='/dashboard.js')await pendingDashboard;
      if(!fs.existsSync(file))return route.fulfill({status:404});
      return route.fulfill({path:file,headers:{'Content-Security-Policy':policy}});
    });
    const page=await context.newPage(),errors=[];
    page.on('pageerror',error=>errors.push(error.message));
    await page.goto(origin+'/'+hash,{waitUntil:'commit'});
    await page.waitForSelector('main > #settings',{state:'attached'});
    async function visiblePage(expected){
      await page.evaluate(()=>new Promise(resolve=>requestAnimationFrame(()=>requestAnimationFrame(resolve))));
      const view=await page.evaluate(()=>({
        sections:[...document.querySelectorAll('main>section')].filter(el=>el.getClientRects().length).map(el=>el.id),
        active:[...document.querySelectorAll('.app-header nav a.active[aria-current="page"]')].map(el=>el.hash)
      }));
      assert.deepEqual(view.sections,[expected]);
      assert.deepEqual(view.active,['#'+expected]);
    }
    await visiblePage(initialPage);
    if(hash==='#settings'){
      // The header can already be used while Wi-Fi is still transferring dashboard.js.
      await page.locator('.app-header nav a[href="#statistics"]').tap();
      await visiblePage('statistics');
      await page.goBack({waitUntil:'commit'});
      await visiblePage('settings');
    }
    release();
    await page.waitForFunction(()=>typeof showPage==='function' && !document.documentElement.hasAttribute('data-initial-page'));
    await visiblePage(initialPage);
    if(hash==='#appearance-settings')assert(await page.locator(hash).evaluate(el=>el.open));
    assert.deepEqual(errors,[]);
  }finally{release();await context.close();}
}
(async()=>{
  const engine=process.env.TEENET_LAYOUT_BROWSER||'chromium';
  assert(['chromium','webkit'].includes(engine));
  const browser=engine==='webkit'?await webkit.launch():await chromium.launch({executablePath:process.env.CHROME_PATH||undefined});
  try{
    for(const [hash,page] of [['','overview'],['#overview','overview'],['#statistics','statistics'],['#settings','settings'],['#appearance-settings','settings'],['#unknown','overview']]){
      await check(browser,hash,page);
    }
  }finally{await browser.close();}
  console.log('PASS '+engine+': correct first page before dashboard.js, including fragment navigation and protected script policy');
})().catch(error=>{console.error(error);process.exitCode=1;});
