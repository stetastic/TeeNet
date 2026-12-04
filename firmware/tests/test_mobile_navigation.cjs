const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {chromium, webkit, devices} = require('playwright');

const preview = path.resolve(__dirname, '../preview');
const origin = 'http://navigation.test';
const categories = ['overview', 'statistics', 'settings'];

async function checkWallboxNavigation(page) {
  const overview=page.locator('.app-header nav a[href="#overview"]');
  const opener=page.locator('.en-wallbox-open');
  const panel=page.locator('#wallbox-expanded');
  const root=page.locator('#teenet-house-mood');

  async function checkClosed() {
    assert(await panel.evaluate(element=>element.hidden));
    assert.equal(await opener.getAttribute('aria-expanded'),'false');
    assert(!await root.evaluate(element=>element.classList.contains('en-wallbox-expanded')));
    assert.equal(await root.locator(':scope > [inert]').count(),0);
  }
  await page.evaluate(()=>window.TeeNetEnergy.setView('graphic'));
  for(const density of ['standard','compact']){
    await page.evaluate(density=>window.TeeNetEnergy.setDensity(density),density);
    await opener.tap();
    assert(await panel.isVisible());
    assert.equal(await opener.getAttribute('aria-expanded'),'true');
    const historySize=await page.evaluate(()=>history.length);
    await overview.tap();
    await checkClosed();
    assert.equal(await overview.getAttribute('aria-current'),'page');
    assert.equal(await page.evaluate(()=>history.length),historySize);
    assert(!await opener.evaluate(element=>element===document.activeElement));

    await opener.tap();
    await panel.press('Escape');
    await checkClosed();
    assert(await opener.evaluate(element=>element===document.activeElement));
    await opener.tap();
    await panel.locator('[data-expanded-power]').tap();
    await checkClosed();
    assert(await opener.evaluate(element=>element===document.activeElement));
  }

  await opener.tap();
  await page.locator('.app-header nav a[href="#statistics"]').tap();
  await page.goBack();
  await page.waitForFunction(()=>location.hash==='#overview'&&!document.getElementById('overview').hidden);
  await checkClosed();

  // The initial dashboard also works when it was opened without a fragment.
  await page.evaluate(()=>history.replaceState(null,'','/'));
  await opener.tap();
  await overview.focus();
  await overview.press('Enter');
  await checkClosed();
  assert.equal(new URL(page.url()).hash,'#overview');
  assert(await overview.evaluate(element=>element===document.activeElement));
}

async function check(browser) {
  const context = await browser.newContext({
    ...devices['iPhone 13'], viewport:{width:375,height:760}, screen:{width:375,height:760}, serviceWorkers:'block',
  });
  const page = await context.newPage();
  const errors = [];
  page.on('pageerror', error => errors.push(error.message));
  try {
    await context.route('**/*', route => {
      const url = new URL(route.request().url());
      const file = path.resolve(preview, decodeURIComponent(url.pathname.slice(1)) || 'index.html');
      if (url.origin !== origin || !file.startsWith(preview+path.sep)) return route.abort();
      if (!fs.existsSync(file)) return route.fulfill({status:404});
      return route.fulfill({path:file});
    });
    await page.addInitScript(() => {
      localStorage.setItem('teenet-demo-terms','2026-10-09.2');
      localStorage.setItem('teenet-demo-device-statistics','false');
      sessionStorage.setItem('teenet-demo-welcome-v1','1');
    });
    await page.goto(origin+'/#overview');
    await page.waitForFunction(() => typeof initialized !== 'undefined' && initialized && online);

    // Keep the charge curve response outstanding until after the next tap. The selected
    // page and its top edge must not depend on either the previous scroll offset or the meter's response.
    await page.evaluate(() => {
      const previous = window.fetch.bind(window);
      const gate = new Promise(resolve => { window.completeCurve = resolve; });
      window.fetch = async (input, options) => {
        const url = new URL(typeof input==='string' ? input : input.url, location.href);
        if (url.pathname==='/api/charge-curve') { window.requestedCurve=true; await gate; }
        if (url.pathname==='/api/history') window.requestedOldPowerChart=true;
        return previous(input,options);
      };
    });
    for (const to of ['statistics','settings','overview','settings','statistics','overview']) {
      await page.evaluate(async categories => {
        window.scrollTo({top:350,behavior:'instant'});
        await new Promise(resolve => requestAnimationFrame(resolve));
        if (scrollY<100) throw Error('Fixture needs a scrolled page');
        window.firstFrame=null;
        // Start at input capture, before the app or the native fragment changes the view.
        document.addEventListener('click', () => {
          requestAnimationFrame(() => {
            window.firstFrame={
              top:scrollY, sections:categories.filter(id => !document.getElementById(id).hidden),
            };
          });
        }, {capture:true,once:true});
      }, categories);
      await page.locator('.app-header nav a[href="#'+to+'"]').tap();
      await page.waitForFunction(() => window.firstFrame);
      const frame = await page.evaluate(() => window.firstFrame);
      assert.deepEqual(frame.sections,[to]);
      assert(Math.abs(frame.top)<=1, to+' retained '+frame.top+' px of the previous scroll position');
      if (to==='statistics') await page.waitForFunction(() => window.requestedCurve);
      if (to==='settings') await page.evaluate(() => window.completeCurve());
    }
    assert(await page.evaluate(() => window.requestedCurve), 'Statistics requests the same charge curve as the wallbox');
    assert(!await page.evaluate(() => window.requestedOldPowerChart),'no additional two-hour power history is requested');

    // Sample at the end of the actual click and in its next frame. Waiting for
    // the requested section here would overlook a frame showing the previous tab.
    const points=await page.evaluate(ids=>{
      window.tabSamples=[];
      let latest=null;
      function record(when){
        window.tabSamples.push({
          when,wanted:latest,hash:location.hash.slice(1),
          visible:ids.filter(id=>!document.getElementById(id).hidden),
        });
      }
      window.addEventListener('click',event=>{
        const link=event.target.closest('.app-header nav a');
        if(!link||!ids.includes(link.hash.slice(1)))return;
        latest=link.hash.slice(1);
        record('click');
        requestAnimationFrame(()=>record('frame'));
      });
      return Object.fromEntries(ids.map(id=>{
        const box=document.querySelector('.app-header nav a[href="#'+id+'"]').getBoundingClientRect();
        return [id,{x:box.x+box.width/2,y:box.y+box.height/2}];
      }));
    },categories);
    const sequence=['settings','statistics','overview','statistics','settings','overview'];
    for(const id of sequence){
      await page.touchscreen.tap(points[id].x,points[id].y);
    }
    await page.waitForFunction(count=>window.tabSamples.filter(s=>s.when==='frame').length>=count,sequence.length);
    const samples=await page.evaluate(()=>window.tabSamples);
    assert.deepEqual(samples.filter(s=>s.when==='click').map(s=>s.wanted),sequence);
    for(const sample of samples){
      assert.equal(sample.hash,sample.wanted,'URL at '+sample.when);
      assert.deepEqual(sample.visible,[sample.wanted],'visible page at '+sample.when);
    }
    await page.goBack();
    await page.waitForFunction(() => location.hash==='#settings' && !document.getElementById('settings').hidden);
    await page.goForward();
    await page.waitForFunction(() => location.hash==='#overview' && !document.getElementById('overview').hidden);
    await checkWallboxNavigation(page);
    await page.goto(origin+'/#appearance-settings');
    await page.waitForFunction(() => {
      const group=document.getElementById('appearance-settings');
      return group.open && !document.getElementById('settings').hidden && group.getClientRects().length;
    });
    assert.deepEqual(errors,[]);
  } finally { await context.close(); }
}

(async () => {
  const engine=process.env.TEENET_LAYOUT_BROWSER || 'chromium';
  assert(['chromium','webkit'].includes(engine));
  const browser=engine==='webkit' ? await webkit.launch() :
    await chromium.launch({executablePath:process.env.CHROME_PATH||undefined});
  try { await check(browser); } finally { await browser.close(); }
  console.log('PASS '+engine+': mobile tabs, wallbox details, focus, back/forward and settings anchors');
})().catch(error => { console.error(error); process.exitCode=1; });
