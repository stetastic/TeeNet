const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {chromium, webkit, devices} = require('playwright');

const preview = path.resolve(__dirname, '../preview');
const origin = 'http://overview.test';
const scenarios = [
  [320,568], [375,667], [390,844], [430,932], [844,390],
  [744,1133], [768,1024], [810,1080], [820,1180], [1024,1366],
  [1024,768], [1080,810], [1180,820], [1366,1024], [1440,900],
];

function measure() {
  const rect = element => {
    const {x,y,width,height} = element.getBoundingClientRect();
    return {x,y,width,height};
  };
  const selectorRect = selector => rect(document.querySelector(selector));
  function textCenter(selector) {
    const range = document.createRange();
    range.selectNodeContents(document.querySelector(selector));
    const bounds = range.getBoundingClientRect();
    return bounds.left + bounds.width/2;
  }
  // Measure the rendered letters, including wraps within one long German word.
  function button(selector) {
    const element = document.querySelector(selector);
    const box = rect(element), lines = new Map();
    const nodes = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
    const range = document.createRange();
    let node, clipped = false;
    while ((node = nodes.nextNode())) {
      for (let i=0; i<node.length; i++) {
        range.setStart(node,i);
        range.setEnd(node,i+1);
        const glyph = range.getBoundingClientRect();
        if (!glyph.width || !glyph.height) continue;
        const y = Math.round(glyph.top);
        lines.set(y, (lines.get(y) || '') + node.data[i]);
        if (glyph.left < box.x-1 || glyph.right > box.x+box.width+1 ||
          glyph.top < box.y-1 || glyph.bottom > box.y+box.height+1) clipped = true;
      }
    }
    return {box, clipped, lines:[...lines.values()].map(s=>s.trim()).filter(Boolean)};
  }
  return {
    width:document.documentElement.clientWidth, contentWidth:document.documentElement.scrollWidth,
    banner:selectorRect('#control-status'), graph:selectorRect('#teenet-house-mood'), control:selectorRect('.control-panel'),
    form:selectorRect('#control-form'), powerLabel:document.querySelector('#power-control-label').textContent,
    powerCenters:['#power-control-label','#desired-power'].map(textCenter),
    battery:selectorRect('#battery-card'), sources:selectorRect('.en-sources'),
    reserve:selectorRect('#battery-reserve-slider'),
    nav:[...document.querySelectorAll('.app-header nav a')].slice(0,3).map(rect),
    modes:['[data-mode="pv"]','[data-mode="manual"]','#apply-control'].map(button),
  };
}

async function check(browser, engine) {
  const deltas = [], failures = [], log = [];
  for (const [width,height] of scenarios) {
    const tablet = Math.min(width,height) >= 740, desktop = width === 1440;
    const stacked = width < 740 || (width <= 1200 && height >= width);
    const device = desktop ? {} : devices[tablet ? 'iPad (gen 7)' : 'iPhone 13'];
    const context = await browser.newContext({...device, viewport:{width,height}, screen:{width,height}, serviceWorkers:'block'});
    const page = await context.newPage();
    page.on('pageerror', err => failures.push(err.message));
    try {
      await context.route('**/*', async route => {
        const url = new URL(route.request().url()), name = decodeURIComponent(url.pathname.slice(1)) || 'index.html';
        const file = path.resolve(preview,name);
        if (url.origin !== origin || !file.startsWith(preview+path.sep)) return route.abort();
        if (!fs.existsSync(file)) return route.fulfill({status:404});
        await route.fulfill({path:file});
      });
      await page.addInitScript(() => {
        localStorage.setItem('teenet-demo-terms','2026-10-09.2');
        localStorage.setItem('teenet-demo-device-statistics','false');
        sessionStorage.setItem('teenet-demo-welcome-v1','1');
      });
      await page.goto(origin+'/#overview');
      await page.waitForFunction(()=>typeof initialized!=='undefined' && initialized && online && !pollRunning);
      // The separate vehicle request inserts the profile name into the graph.
      // Compare both modes after this initial layout change has finished.
      await page.waitForFunction(()=>window.teenetVehicles?.energyStatus().profilesEnabled);
      await page.evaluate(async () => {
        await document.fonts.ready;
        clearTimeout(pollTimer);
        schedulePoll = () => {};
        await api('/api/control',{enabled:false,mode:'off'});
        await pollStatus();
        await TeeNetEnergy.setView('graphic');
      });
      for (const density of ['standard','compact']) {
        await page.evaluate(density => TeeNetEnergy.setDensity(density),density);
        const modes = [];
        for (const mode of ['manual','pv']) {
          await page.evaluate(async mode => {
            Object.assign(state,{mode:'off',enabled:false,preferred_mode:mode,zero_feed_enabled:true,
              basic_mode:false,charge_plan_enabled:false,battery_protect:true,current_a:12,
              fixed_charge_phases:3,charge_phases:3,phase_switch_enabled:false,pv_preview_kw:0});
            render();
            await new Promise(resolve => requestAnimationFrame(()=>requestAnimationFrame(resolve)));
          }, mode);
          const m = await page.evaluate(measure);
          modes.push(m);
          const name = [engine,width+'×'+height,density,mode].join(' ');
          const expect = (condition,message) => {if(!condition) failures.push(name+' '+message);};
          const [pv,manual,action]=m.modes.map(button=>button.box);
          const right=box=>box.x+box.width;
          const dashboardLeft=Math.min(m.graph.x,m.control.x), dashboardRight=Math.max(right(m.graph),right(m.control));
          expect(m.banner.height>0 && Math.abs(m.banner.x-dashboardLeft)<1 && Math.abs(right(m.banner)-dashboardRight)<1,
            `Statusbanner [${m.banner.x}, ${right(m.banner)}] ist zu den Kacheln [${dashboardLeft}, ${dashboardRight}] versetzt`);
          expect(action.width>0 && Math.abs(action.x-m.form.x)<1 && Math.abs(right(action)-right(m.form))<1,
            'Start/Stopp füllt die Ladesteuerung nicht aus');
          expect(m.powerLabel===(mode==='pv'?'Automatischer Sollwert':'Manueller Sollwert'),
            'unerwartete Leistungsbeschriftung '+m.powerLabel);
          const cardCenter=m.control.x+m.control.width/2;
          expect(m.powerCenters.every(center=>Math.abs(center-cardCenter)<1),
            'Sollwert-Beschriftung oder kW-Wert außerhalb der Kachelmitte');
          if (density==='compact') {
            expect(Math.abs(manual.y-pv.y)<1 && Math.abs(manual.width-pv.width)<1 &&
              pv.x>right(manual) && Math.min(manual.height,pv.height)>=44,
              'Betriebsarten in der Kompaktansicht brauchen zwei gleich breite Tasten in einer Zeile');
          }
          expect(m.contentWidth<=width+1 && m.width===width, 'horizontales Überlaufen '+m.contentWidth);
          const sideBySide = m.graph.x+m.graph.width<=m.control.x+1;
          expect(m.nav.length===3,'Hauptnavigation unvollständig');
          if (width<=1200) expect(Math.abs(m.nav[0].y-m.nav[2].y)<1,'Navigation beansprucht seitlich Platz');
          if (width>1200) expect(m.nav[0].y<m.nav[2].y,'Desktopnavigation fehlt');
          if (!stacked) {
            expect(sideBySide, 'Grafik und Ladekachel werden gestapelt');
            if (sideBySide) {
              expect(Math.abs(m.graph.y-m.control.y)<1,'obere Kante versetzt');
              expect(Math.abs(m.graph.y+m.graph.height-m.battery.y-m.battery.height)<1,'untere Kante versetzt');
            }
          }
          if (stacked) {
            expect(!sideBySide && m.graph.y>=m.control.y+m.control.height-1,'Grafik muss unter der Ladekachel stehen');
            expect(m.battery.y>=m.graph.y+m.graph.height-1,'Hausakku muss unter der Grafik stehen');
            expect(Math.abs(m.graph.width-m.control.width)<1,'Kacheln nutzen unterschiedliche Breiten');
          }
          if (density==='standard') {
            const modeGap=pv.x-right(manual);
            expect(modeGap>=4 && modeGap<=16,`Abstand zwischen Manuell und PV-Überschuss: ${modeGap} px`);
            expect(Math.abs(action.x-manual.x)<1 && Math.abs(right(action)-right(pv))<1,
              'Start/Stopp ist seitlich zu den Betriebsarten versetzt');
            expect(action.y>=Math.max(manual.y+manual.height,pv.y+pv.height)-1,
              'Start/Stopp steht nicht unter den Betriebsarten');
            for (const b of m.modes) {
              expect(b.box.height>=44 && b.box.width>=44,'zu kleine Schaltfläche');
              expect(!b.clipped && b.lines.length>0, 'abgeschnittene Beschriftung '+b.lines);
              expect(b.lines.length<=2 && !b.lines.some(line=>line.length===1),'zerstückelte Beschriftung '+b.lines);
            }
            if (width<=390) expect(m.modes[0].lines.length===1,'PV-Beschriftung mehrzeilig');
            if (mode==='pv') log.push([width,height,Math.round(m.control.height),m.modes[0].lines.join('|'),sideBySide,
              Math.round(m.graph.y+m.graph.height)].join(' '));
          }
        }
        const diff = Math.max(...['sources','reserve'].map(key=>Math.abs(modes[0][key].y-modes[1][key].y)));
        deltas.push(diff);
        if (diff>1) failures.push([engine,width,height,density,'Versatz',diff].join(' '));
        await page.evaluate(()=>{state.battery_protect=false; render();});
        const hidden = await page.evaluate(measure);
        if (hidden.battery.height!==0) failures.push([engine,width,density,'deaktivierter Hausakku sichtbar'].join(' '));
        if (stacked && hidden.graph.y<hidden.control.y+hidden.control.height-1) {
          failures.push([engine,width,density,'Kachelreihenfolge ohne Hausakku'].join(' '));
        }
      }
      if (width===820 && height===1180) {
        // Rotate the running dashboard, including its observers, without a reload.
        await page.evaluate(()=>{state.battery_protect=true; render();});
        for (const viewport of [{width:1180,height:820},{width:820,height:1180}]) {
          await page.setViewportSize(viewport);
          await page.waitForFunction(({width,height})=>{
            if (innerWidth!==width || innerHeight!==height) return false;
            const graph=document.querySelector('#teenet-house-mood').getBoundingClientRect();
            const controls=document.querySelector('.control-panel').getBoundingClientRect();
            return width>height ? graph.right<=controls.left+1 : graph.top>=controls.bottom-1;
          },viewport,{timeout:5000});
          assert.equal(await page.evaluate(()=>document.documentElement.scrollWidth),viewport.width);
        }
      }
    } catch (error) {throw new Error([engine,width,height,...failures,error.message].join(' '));}
    finally {await context.close();}
  }
  console.log(engine+' (Breite Höhe Ladekachelhöhe PV-Schriftbild Zweispaltig Grafikunterkante)\n'+log.join('\n'));
  console.log(engine+' maximaler Versatz beim Moduswechsel: '+Math.max(...deltas)+' px');
  assert.equal(failures.length,0,failures.join('\n'));
}

(async () => {
  const engine = process.env.TEENET_LAYOUT_BROWSER || 'chromium';
  assert(['chromium','webkit'].includes(engine));
  const browser = engine==='webkit' ? await webkit.launch() :
    await chromium.launch({executablePath:process.env.CHROME_PATH||undefined});
  try {await check(browser,engine);} finally {await browser.close();}
})().catch(err=>{console.error(err); process.exitCode=1;});
