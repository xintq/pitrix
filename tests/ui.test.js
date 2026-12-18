// bun test tests/ui.test.js；需要 Chrome。仅本机模拟 API，绝不访问实物设备。
import { test, expect } from 'bun:test';
import { readFile, mkdtemp, writeFile, rm } from 'node:fs/promises';
import { spawn } from 'node:child_process';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { once } from 'node:events';
const html = await readFile(new URL('../public/index_v2.html', import.meta.url), 'utf8');
const placeDirectory = await readFile(new URL('../public/weather-places.tsv', import.meta.url), 'utf8');
const initial = {app_repeat_time:1,enable_bme_app:0,enable_pi_temp_app:1,brightness:50,night_end_hour:6,night_start_hour:18,start_hour:6,stop_hour:22,transition_delay_ms:60,weather_url:'',weather_user_agent:'User-Agent: PiTrix weather display',pi_temp_path:'/sys/class/thermal/thermal_zone0/temp'};
const chrome = process.env.CHROME_BIN || (process.platform === 'darwin' ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : 'chromium');
async function until(fn, msg) { for (let i=0;i<120;i++){ const v=await fn(); if(v)return v; await Bun.sleep(50); } throw Error(msg); }

test('真实 Chrome：点阵、草稿、保存与重载、天气地点、断线和移动布局', async () => {
  const profile=await mkdtemp(join(tmpdir(),'pitrix-ui-')); let stored={...initial}, lastPost=null, saveFails=false, loadFails=false;
  let directoryRequests=0, directory=placeDirectory.slice(0,100);
  const server=Bun.serve({hostname:'127.0.0.1',port:0, fetch(req){
    const u=new URL(req.url);
    if(u.pathname==='/weather-places.tsv') {
      directoryRequests++;
      return new Response(directory,{headers:{'Content-Type':'text/tab-separated-values;charset=utf-8'}});
    }
    if(u.pathname==='/api/config') {
      if(req.method==='POST') return req.json().then(body=>{lastPost=body;if(saveFails)return Response.json({result:'failed',reason:'模拟保存失败'},{status:500});stored=body.config;return Response.json({result:'success'},{status:201});});
      return loadFails ? Response.json({reason:'模拟不可用'},{status:503}) : Response.json(stored);
    }
    if(u.pathname==='/') return new Response(html.replace('<head>', `<head><script>
    window.streams=[];
    window.EventSource=class extends EventTarget {
      constructor(url) {
        super();
        if(url!='/api/screen_sse')throw Error('错误的 SSE 地址');
        streams.push(this);
        window.stream=this;
        queueMicrotask(()=>this.onopen?.());
      }
      close(){this.closed=true;}
    };
    window.frame=(leds,target=stream)=>target.dispatchEvent(new MessageEvent('screen_update',{data:JSON.stringify({ledstring:leds,timestamp:123})}));
    window.setHidden=value=>{
      Object.defineProperty(document,'hidden',{value,configurable:true});
      document.dispatchEvent(new Event('visibilitychange'));
    };
    </script>`),{headers:{'Content-Type':'text/html;charset=utf-8'}});
    return new Response(null,{status:404});
  }});
  let ws,proc;
  try {
    proc=spawn(chrome,['--headless','--disable-gpu','--disable-background-networking','--disable-component-update','--disable-sync','--no-default-browser-check','--no-first-run','--remote-debugging-address=127.0.0.1','--remote-debugging-port=0',`--user-data-dir=${profile}`,'about:blank'],{stdio:'ignore'});
    const port=await until(async()=>{try{return (await readFile(join(profile,'DevToolsActivePort'),'utf8')).split('\n')[0];}catch{return false;}},'Chrome 未启动');
    const page=(await (await fetch(`http://127.0.0.1:${port}/json/list`)).json()).find(p=>p.type==='page');
    ws=new WebSocket(page.webSocketDebuggerUrl); await new Promise((ok,no)=>{ws.onopen=ok;ws.onerror=no;});
    let seq=0; const pending=new Map(); ws.onmessage=e=>{const m=JSON.parse(e.data), cb=pending.get(m.id);if(cb){pending.delete(m.id);m.error? cb[1](Error(m.error.message)):cb[0](m.result);}};
    const cdp=(method,params={})=>new Promise((ok,no)=>{const id=++seq;pending.set(id,[ok,no]);ws.send(JSON.stringify({id,method,params}));});
    const js=async expression=>{const r=await cdp('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});if(r.exceptionDetails)throw Error(r.exceptionDetails.exception?.description || r.exceptionDetails.text);return r.result.value;};
    const ready=()=>js(`document.querySelector('#dirtyStatus')?.textContent==='无未保存修改'`);
    const click=id=>js(`document.getElementById(${JSON.stringify(id)}).click()`);
    const feedback=kind=>js(`document.querySelector('#formFeedback').dataset.kind===${JSON.stringify(kind)} && !document.querySelector('#configFields').disabled`);
    const screenshot=async name=>{if(process.env.PITRIX_SCREENSHOT_DIR){const {data}=await cdp('Page.captureScreenshot',{format:'png'}); await writeFile(join(process.env.PITRIX_SCREENSHOT_DIR,name+'.png'),Buffer.from(data,'base64'),{flag:'wx'});}};
    await cdp('Emulation.setDeviceMetricsOverride',{width:1120,height:800,deviceScaleFactor:1,mobile:false});
    loadFails=true; await cdp('Page.navigate',{url:`http://127.0.0.1:${server.port}/`});
    await until(()=>js(`document.querySelector('#formFeedback')?.dataset.kind==='error'`),'初次读取失败未提示');
    expect(await js(`document.querySelector('#configFields').disabled && document.querySelector('#saveConfig').disabled`)).toBe(true);
    loadFails=false; await click('loadConfig'); await until(ready,'配置加载失败');
    expect(await js("$('placeName').textContent")).toBe('北京市（示例地点）');
    expect(await js("$('placeHint').textContent")).toBe('仅使用 Open-Meteo。');
    expect(await js("$('weather_url').required")).toBe(false);
    expect(await js(`document.querySelector('a[href="/icon-gallery.html"]')===null && !document.body.textContent.includes('图标与全屏动画选稿')`)).toBe(true);
    expect(await js(`document.querySelector('a[href="/weather-preview.html"]')!==null`)).toBe(true);
    expect(await js(`Array.from(document.querySelectorAll('#configFields input[name]'),x=>x.name).sort()`)).toEqual([...Object.keys(initial),'weather_place_code'].sort());
    // 固定测试帧：原始 32×8 蛇形物理编号。
    await js(`window.leds=Array(256).fill(0);{const rows=['01110111101000101110','10001000101000110001','10001000101000100001','01101001001111100010','10001010000000100100','10001100000000101000','01110111100000111111'];rows.forEach((s,y)=>[...s].forEach((v,x)=>{const col=x+6; if(v==='1')leds[col*8+(col%2?7-y:y)]=0xe4c388;}));}leds[0]=0x123456;leds[15]=0xff0011;frame(leds)`);
    expect(await js(`Array.from(document.querySelector('canvas').getContext('2d').getImageData(30,10,1,1).data)`)).toEqual([255,0,17,255]);
    // 首帧之后只重画变化的 RGB，保留蛇形坐标、熄灭的像素和检查光标。
    await js(`window.fillCount=0; window.rawFill=ctx.fillRect;
      ctx.fillRect=function(...args){fillCount++;return rawFill.apply(this,args)};
      window.cell=(x,y)=>Array.from(ctx.getImageData(x*20+10,y*20+10,1,1).data);
      canvas.focus();
      canvas.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight'}));
      frame(leds); leds[15]=0xffff0011; frame(leds)`);
    expect(await js(`fillCount`)).toBe(0);
    expect(await js(`$('pixelReadout').textContent`)).toContain('灯 15 · #FF0011');
    await js(`leds[15]=0; frame(leds)`);
    expect(await js(`[fillCount,cell(1,0),cell(0,0)]`)).toEqual([1,[0,0,0,255],[18,52,86,255]]);
    expect(await js(`$('pixelReadout').textContent`)).toContain('灯 15 · #000000');
    await js(`frame([1]);frame(Array(256).fill(-1))`);
    expect(await js(`[fillCount,cell(0,0),$('pixelCursor').hidden]`)).toEqual([1,[18,52,86,255],false]);
    await js(`ctx.clearRect(0,0,640,160); canvas.dispatchEvent(new Event('contextrestored'))`);
    expect(await js(`[fillCount,cell(0,0)]`)).toEqual([258,[18,52,86,255]]);
    await js(`ctx.fillRect=rawFill; canvas.blur(); leds[15]=0xff0011; frame(leds)`);
    await js(`document.querySelector('#themeMode').value='light';document.querySelector('#themeMode').dispatchEvent(new Event('change'))`);
    expect(await js(`document.documentElement.dataset.tone`)).toBe('light'); await screenshot('desktop');
    await click('tab-advanced'); await js(`window.oldInput=document.querySelector('#weather_url');oldInput.focus();oldInput.value='https://example.invalid/draft';oldInput.dispatchEvent(new Event('input',{bubbles:true}));frame(leds);frame(leds)`);
    expect(await js(`oldInput===document.activeElement && oldInput===document.querySelector('#weather_url') && oldInput.value.endsWith('/draft')`)).toBe(true);
    await click('loadConfig'); expect(await js(`!document.querySelector('#reloadGuard').hidden`)).toBe(true); await click('keepEditing');
    saveFails=true; await click('saveConfig'); await until(()=>feedback('error'),'未显示保存失败'); expect(await js(`oldInput.value.endsWith('/draft') && !document.querySelector('#saveConfig').disabled`)).toBe(true);
    loadFails=true; await click('loadConfig'); await click('discardReload'); await until(()=>feedback('error'),'未显示载入失败'); expect(await js(`oldInput.value.endsWith('/draft')`)).toBe(true);
    saveFails=false; loadFails=false; await click('saveConfig'); await until(ready,'保存失败'); expect(lastPost).toEqual({config:{...initial,weather_url:'https://example.invalid/draft',weather_place_code:''}});
    await click('tab-apps'); await click('enable_bme_app'); await click('enable_pi_temp_app'); await click('saveConfig'); await until(ready,'应用开关保存失败');
    expect([lastPost.config.enable_bme_app,lastPost.config.enable_pi_temp_app]).toEqual([1,0]);
    await click('tab-time'); await js(`window.changeInput=(id,v)=>{const el=document.getElementById(id);el.value=v;el.dispatchEvent(new Event('input',{bubbles:true}));};changeInput('start_hour',22);changeInput('stop_hour',6)`); expect(await js(`document.querySelector('#scheduleSummary').textContent`)).toContain('次日');
    await js(`changeInput('start_hour',6)`); expect(await js(`document.querySelector('#scheduleSummary').textContent`)).toContain('全天关闭');
    await click('loadConfig'); await click('discardReload'); await until(ready,'重载未还原');
    // 第一轮真实重试；其余轮次通过假定时器检验间隔与取消，避免等待数分钟。
    await js(`window.oldStream=stream;stream.onerror()`);
    expect(await js(`$('sseStatus').textContent`)).toContain('3 秒');
    await until(()=>js(`oldStream!==stream`),'断线未重连');
    await js(`window.timeouts=new Map();window.timerId=0;
      window.realSetTimeout=window.setTimeout;window.realClearTimeout=window.clearTimeout;
      window.setTimeout=(fn,ms)=>{timeouts.set(++timerId,{fn,ms});return timerId};
      window.clearTimeout=id=>timeouts.delete(id);
      window.retryNow=()=>{const {fn}=timeouts.get(timerId);timeouts.delete(timerId);fn()};
      window.nextDelays=()=>Array.from(timeouts.values(),t=>t.ms)`);
    for (const delay of [6000,12000,24000,30000,30000]) {
      await js(`stream.onerror(); stream.onerror(); setHidden(false)`);
      expect(await js(`nextDelays()`)).toEqual([delay]);
      await js(`retryNow()`);
    }
    await js(`frame(leds);stream.onerror()`);
    expect(await js(`nextDelays()`)).toEqual([3000]);
    await js(`setHidden(true); window.created=streams.length;
      window.dispatchEvent(new PageTransitionEvent('pageshow',{persisted:true}))`);
    expect(await js(`[nextDelays().length,streams.length-created,streams.every(s=>s.closed)]`)).toEqual([0,0,true]);
    await js(`window.setTimeout=realSetTimeout;window.clearTimeout=realClearTimeout;
      setHidden(false);setHidden(false);window.dispatchEvent(new PageTransitionEvent('pageshow',{persisted:true}))`);
    expect(await js(`[streams.length-created,streams.filter(s=>!s.closed).length]`)).toEqual([1,1]);
    await js(`window.departed=stream;setHidden(true);setHidden(false);
      departed.onerror();departed.onopen();frame(Array(256).fill(0),departed)`);
    expect(await js(`[departed.closed,streams.length-created,streams.filter(s=>!s.closed).length,cell(0,0),$('sseStatus').dataset.state]`)).toEqual([true,2,1,[18,52,86,255],'online']);
    await click('toggleSSE');
    await js(`setHidden(true);setHidden(false);window.dispatchEvent(new PageTransitionEvent('pageshow',{persisted:true}))`);
    expect(await js(`[stream.closed,streams.length-created,$('sseStatus').textContent.includes('暂停')]`)).toEqual([true,2,true]);
    await click('toggleSSE');
    expect(await js(`[streams.length-created,streams.filter(s=>!s.closed).length]`)).toEqual([3,1]);
    await js(`delete document.hidden`);

    // 仅打开天气分组才加载地名。目录传输中断时保留设备地点，其他修改照常保存。
    expect(directoryRequests).toBe(0);
    const place=()=>js("$('weather_place_code').value");
    const select=async(id,code)=>{
      const selected=await js(`(() => {
        const el=document.getElementById(${JSON.stringify(id)});
        if (el.disabled || !el.offsetWidth) throw Error('地区选择不可用');
        el.value=${JSON.stringify(code)};
        el.dispatchEvent(new Event('change',{bubbles:true}));
        return el.value;
      })()`);
      expect(selected).toBe(code);
    };
    const search=async term=>{
      await js(`changeInput('placeQuery',${JSON.stringify(term)})`);
      await click('findPlace');
    };
    stored.weather_place_code='330106012';
    await click('loadConfig'); await until(async()=>await place()==='330106012','设备地点未读取');
    await click('tab-weather'); await until(()=>js("!$('retryPlaces').hidden"),'目录不完整时未提示重试');
    expect(await js("$('placeStatus').textContent")).toContain('目录不完整');
    expect(await place()).toBe('330106012');
    await click('tab-apps'); await click('enable_bme_app'); await click('saveConfig'); await until(ready,'目录异常影响其他设置保存');
    expect(lastPost.config.weather_place_code).toBe('330106012');
    directory=placeDirectory;
    await click('tab-weather'); await until(()=>js("!$('placeSelector').hidden"),'地点目录重试失败');
    expect(await js("$('placeName').textContent")).toBe('浙江省杭州市西湖区灵隐街道');
    expect(await js("$('placeHint').textContent")).toContain('30.2611');
    expect(await js("levels.map(s=>s.value)")).toEqual(['33','3301','330106','330106012']);
    expect(await js("$('placeProvince').options.length")).toBe(35);
    await cdp('Emulation.setDeviceMetricsOverride',{width:1120,height:1080,deviceScaleFactor:1,mobile:false});
    await screenshot('weather');
    await select('placeTown',''); expect(await place()).toBe('330106');
    expect(await js("$('saveConfig').disabled")).toBe(false);
    await select('placeCounty',''); expect(await place()).toBe('3301');
    await click('saveConfig'); await until(ready,'市级地点保存失败');
    expect(lastPost.config.weather_place_code).toBe('3301');
    await select('placeCounty','330106'); await select('placeTown','330106012');
    await select('placeProvince','41');
    expect(await js("levels.map(s=>s.value)")).toEqual(['41','','','']);
    expect(await js("$('saveConfig').disabled")).toBe(true);
    await select('placeCity','4190');
    expect(await js("$('saveConfig').disabled")).toBe(true);
    expect(await js("$('formFeedback').textContent")).toContain('继续选择地区');
    await select('placeCounty','419001');
    expect(await js("$('saveConfig').disabled")).toBe(false);
    expect(await js("$('placeName').textContent")).toBe('河南省济源市');
    for (const code of ['11','12','31','50']) {
      await select('placeProvince',code);
      expect(await js("$('placeCity').parentElement.hidden && !$('placeCounty').disabled && !$('saveConfig').disabled")).toBe(true);
    }
    await select('placeCounty','500103'); await select('placeCounty','500229');
    expect(await js("$('placeName').textContent")).toBe('重庆市城口县');
    for (const code of ['81','82']) {
      await select('placeProvince',code);
      expect(await js("$('placeCity').disabled && !$('saveConfig').disabled")).toBe(true);
    }
    await search('朝阳区');
    expect(await js("Array.from($('placeMatches').children,b=>b.textContent)")).toEqual(['北京市朝阳区','吉林省长春市朝阳区']);
    expect(await place()).toBe('82');
    await js("$('placeMatches').lastElementChild.click()");
    expect(await place()).toBe('220104');
    await search('杭州市朝阳区');
    expect(await js("$('matchStatus').textContent")).toContain('未找到');
    expect(await js("$('saveConfig').disabled")).toBe(true);
    await js("changeInput('placeQuery','')");
    expect(await js("$('saveConfig').disabled")).toBe(false);
    await search('中山'); expect(await js("$('placeMatches').childElementCount")).toBe(12);
    await js("changeInput('placeQuery','杭州 西湖 灵隐');$('placeQuery').dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true,cancelable:true}))");
    expect(await place()).toBe('330106012');
    expect(lastPost.config.weather_place_code).toBe('3301');
    await click('tab-display'); await click('tab-weather');
    expect(await js("$('tab-weather').dataset.changed")).toBe('true');
    expect(directoryRequests).toBe(2);
    await click('saveConfig'); await until(ready,'街道保存失败');
    expect(lastPost.config.weather_place_code).toBe('330106012');
    await click('resetPlace');
    expect(await place()).toBe('');
    expect(await js("$('placeName').textContent")).toBe('北京市（示例地点）');
    expect(await js("$('placeHint').textContent")).toContain('NMC');
    await click('loadConfig'); await click('discardReload'); await until(ready,'天气草稿重载失败');
    expect(await js("levels.map(s=>s.value)")).toEqual(['33','3301','330106','330106012']);
    await click('resetPlace'); await click('saveConfig'); await until(ready,'默认地点保存失败');
    expect(lastPost.config.weather_place_code).toBe('');
    await click('tab-advanced');
    await js("changeInput('weather_url','missing-scheme')");
    await click('saveConfig');
    expect(await js("$('weather_url').getAttribute('aria-invalid')")).toBe('true');
    expect(lastPost.config.weather_url).toBe('https://example.invalid/draft');
    await js("changeInput('weather_url','')");
    expect(await js("$('placeHint').textContent")).toBe('仅使用 Open-Meteo。');
    await click('saveConfig'); await until(ready,'清空备用地址失败');
    expect(lastPost.config.weather_url).toBe('');
    delete stored.weather_url;
    await click('loadConfig'); await until(()=>feedback('success'),'缺省备用地址时载入失败');
    expect(await js("$('weather_url').value")).toBe('');
    await js(`const t=document.querySelector('#themeMode');t.value='dark';t.dispatchEvent(new Event('change'));frame(leds)`);
    await cdp('Emulation.setDeviceMetricsOverride',{width:375,height:812,deviceScaleFactor:1,mobile:true}); await click('tab-display');
    expect(await js(`document.documentElement.scrollWidth <= innerWidth && document.documentElement.dataset.tone==='dark'`)).toBe(true); await screenshot('mobile-dark');
    await click('tab-weather'); await search('朝阳区');
    for (const width of [320,375,560,1024]) {
      await cdp('Emulation.setDeviceMetricsOverride',{width,height:812,deviceScaleFactor:1,mobile:width<600});
      expect(await js("document.documentElement.scrollWidth <= innerWidth && tabs.every(t=>t.scrollWidth<=t.clientWidth && t.offsetHeight<50)")).toBe(true);
    }
  } finally {ws?.close(); if(proc && proc.exitCode===null){const exited=once(proc,'exit');proc.kill();await exited;} server.stop(true);await rm(profile,{recursive:true,force:true});}
},30000);
