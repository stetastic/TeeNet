const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert/strict');
const source=fs.readFileSync('main/dashboard.js','utf8');
const bootstrap=fs.readFileSync('main/health.js','utf8').split('/* Dashboard startup routing */')[1];
function part(first,next){
  const at=source.indexOf(first),end=source.indexOf(next,at+first.length);
  assert(at>=0&&end>at);
  return source.slice(at,end);
}
const nodes=new Map();
function node(id){
  if(!nodes.has(id))nodes.set(id,{hidden:false,tagName:'SECTION',id,value:'1',scrollIntoView:()=>anchors.push(id)});
  return nodes.get(id);
}
const requests=[],frames=new Map(),anchors=[],scrolls=[],tables=[],curveViews=[];
let now=0,frameId=0;
const ctx={
  $:node,location:{hash:'#overview'},document:{documentElement:{dataset:{}},hidden:false,querySelector:()=>node('status-wrap'),querySelectorAll:()=>[]},
  window:{scrollTo:opts=>scrolls.push(opts),addEventListener(){}},Date:{now:()=>now},state:{enabled:false},
  online:true,initialized:true,TeeNetChargeCurve:{show:chart=>curveViews.push(chart.id)},refreshStatusProfile(){},
  sessionDateQuery:()=>'',renderSessions:page=>tables.push(page),clearSessions:()=>assert.fail('unexpected sessions error'),
  requestAnimationFrame:fn=>{frames.set(++frameId,fn);return frameId;},cancelAnimationFrame:id=>frames.delete(id),
  api:(path,body)=>{assert.equal(body,undefined);return new Promise(resolve=>requests.push({path,resolve}));}
};
vm.createContext(ctx);
vm.runInContext(bootstrap+'\n'+part('let sessionsBusy=','function sessionShare')+part('async function loadSessions(','function shellPinChoices')+
  part('function statisticsVisible()','let pollTimer=')+part('let pageFrame;','const donateUrl='),ctx);
function go(hash){ctx.location.hash=hash;ctx.showPage();}
function paint(){for(const [id,fn] of [...frames]){frames.delete(id);fn();}}
const settled=()=>new Promise(resolve=>setImmediate(resolve));
async function checkSharedCurve(){
  const energy=fs.readFileSync('main/energy.js','utf8');
  const first=energy.indexOf('const TeeNetChargeCurve='),end=energy.indexOf('/* Expand the wallbox',first);
  assert(first>=0&&end>first);
  const requests=[];
  let time=0;
  const context=vm.createContext({
    document:{hidden:false},Date:{now:()=>time},AbortController,setTimeout,clearTimeout,
    fetch:(path,options)=>{
      assert.equal(path,'/api/charge-curve');assert.equal(options.cache,'no-store');
      return new Promise(resolve=>requests.push(resolve));
    }
  });
  const {show}=vm.runInContext(energy.slice(first,end)+'\nTeeNetChargeCurve',context);
  function chart(){
    const svg={innerHTML:'',setAttribute(){}},note={};
    return {svg,hidden:false,closest(){return this.hidden?this:null;},querySelector(sel){return sel==='svg'?svg:note;}};
  }
  const stats=chart(),wallbox=chart();
  const trace={active:true,duration_s:120,points:[{s:0,w:0,target_w:6000},{s:120,w:6200,target_w:6500}]};
  const respond=async (i,data)=>{requests[i]({ok:true,json:async()=>data});await settled();};
  show(stats,true,true);assert.equal(requests.length,1);
  const loading=stats.svg.innerHTML;
  stats.hidden=true;show(wallbox,true,true);
  assert.equal(requests.length,1,'an open request is shared across both charts');
  await respond(0,trace);
  assert.equal(stats.svg.innerHTML,loading,'late samples do not redraw a hidden chart');
  const lines=wallbox.svg.innerHTML;
  assert.match(lines,/class="en-chart-actual" d="M[^"]*L/);
  assert.match(lines,/class="en-chart-target" d="M[^"]*L/);
  wallbox.hidden=true;stats.hidden=false;time=2999;
  show(stats,true,true);
  assert.equal(requests.length,1);assert.equal(stats.svg.innerHTML,lines,'both views render the same samples');
  time=3000;show(stats,true,true);assert.equal(requests.length,2,'a running curve refreshes');
  await respond(1,{...trace,active:false});
  time=62999;show(stats,true,false);assert.equal(requests.length,2,'a completed session remains cached');
  time=63000;context.document.hidden=true;show(stats,true,false);assert.equal(requests.length,2);
  context.document.hidden=false;show(stats,true,false);assert.equal(requests.length,3);
  await respond(2,{...trace,active:false});
}
(async()=>{
  await checkSharedCurve();
  go('#statistics');go('#settings');paint();
  assert.equal(requests.length,0,'a tab left before first paint does no archive work');
  assert.deepEqual(curveViews,[],'no curve is requested for a skipped tab');
  assert.equal(scrolls.at(-1).top,0);assert.equal(scrolls.at(-1).behavior,'instant');
  go('#statistics');paint();
  assert.deepEqual(requests.map(r=>r.path),['/api/sessions?&offset=0']);
  assert.deepEqual(curveViews,['statistics-curve']);
  go('#overview');paint();
  requests[0].resolve({days:[{}],count:1});
  await settled();
  assert.equal(tables.length,0,'do not build hidden tables during an unrelated tap');
  assert.equal(curveViews.length,1,'no curve refresh triggered by a hidden response');
  go('#statistics');paint();assert.equal(tables.length,1);
  assert.equal(requests.length,1,'returning reuses the session response');
  go('#settings');go('#statistics');paint();assert.equal(tables.length,1,'preserve expanded and focused table rows');
  now=30001;go('#statistics');paint();
  assert.equal(requests.length,2);assert.match(requests[1].path,/^\/api\/sessions/);
  now=60001;go('#statistics');paint();
  assert.equal(requests.length,2,'a delayed session fetch is not duplicated');
  node('maintenance').tagName='DETAILS';node('diagnostic-settings').parentElement=node('maintenance');
  go('#diagnostic-settings');assert(node('maintenance').open);
  go('#overview');paint();assert.deepEqual(anchors,[],'old deep link cannot scroll the new screen');
  go('#diagnostic-settings');paint();assert.deepEqual(anchors,['diagnostic-settings']);
  go('#settings');assert.equal(node('settings').hidden,false);assert.equal(node('statistics').hidden,true);
  let intercepted=0;
  const tap={button:0,currentTarget:{hash:'#settings'},preventDefault(){intercepted++;}};
  const scrollCount=scrolls.length;
  ctx.navigateMainTab(tap);
  assert.equal(scrolls.length,scrollCount+1,'retapping the active tab restores the top including the status bar');
  ctx.navigateMainTab({...tap,ctrlKey:true});
  ctx.navigateMainTab({...tap,button:1});
  ctx.navigateMainTab({...tap,currentTarget:{hash:'#diagnostic-settings'}});
  assert.equal(intercepted,1,'deep links and modified clicks retain native navigation');
  ctx.window.history={pushState(state,title,hash){ctx.location.hash=hash;}};
  ctx.HashChangeEvent=class {constructor(type){this.type=type;}};
  let notifications=0;
  ctx.window.dispatchEvent=event=>{assert.equal(event.type,'hashchange');notifications++;ctx.showPage();};
  ctx.navigateMainTab({...tap,currentTarget:{hash:'#overview'}});
  assert.equal(notifications,1);
  assert.equal(node('settings').hidden,true);
  assert.equal(node('overview').hidden,false,'the new category is visible before the tap completes');
  console.log('PASS: navigation, immediate scroll reset, superseded deep anchors, archive freshness, late and concurrent responses');
})().catch(err=>{console.error(err);process.exitCode=1;});
