'use strict';
const page=document.body.dataset.page;
let csrf='';
const $=id=>document.getElementById(id);
const fmt=(v,d=2)=>typeof v==='number'&&Number.isFinite(v)?v.toFixed(d):'—';
function msg(id,text,error=false){const el=$(id);if(el){el.textContent=text;el.style.color=error?'#b45a31':'#15775c'}}
async function api(path,opts={}){
  const init={credentials:'same-origin',cache:'no-store',...opts};
  if(opts.method==='POST')init.headers={'Content-Type':'application/x-www-form-urlencoded','X-GMS-CSRF':csrf,...(opts.headers||{})};
  const r=await fetch(path,init);
  if(r.status===401 && page!=='login'){location.href='/login';throw new Error('Sesi habis')}
  const data=await r.json();
  if(!r.ok)throw new Error(data.error||'Permintaan gagal');
  return data;
}
function formBody(form){return new URLSearchParams(new FormData(form)).toString()}
function toggleBusy(form,busy){const btn=form.querySelector('button[type="submit"]');if(btn)btn.disabled=busy}
async function setupLogin(){
  const form=$('login-form');
  form.addEventListener('submit',async ev=>{
    ev.preventDefault();toggleBusy(form,true);msg('message','Memeriksa akses…');
    try{await api('/api/login',{method:'POST',body:formBody(form)});location.href='/dashboard'}
    catch(e){msg('message',e.message,true)}finally{toggleBusy(form,false)}
  });
}
async function logout(){try{await api('/api/logout',{method:'POST',body:''})}catch(e){} location.href='/login'}
function nav(){const btn=$('logout');if(btn)btn.addEventListener('click',logout)}
const samples=[];
function drawTrend(){
  const canvas=$('trend');if(!canvas)return;
  const scale=window.devicePixelRatio||1;
  const r=canvas.getBoundingClientRect();
  const width=Math.max(320,Math.round(r.width*scale)),height=Math.round(240*scale);
  if(canvas.width!==width||canvas.height!==height){canvas.width=width;canvas.height=height}
  const c=canvas.getContext('2d');c.clearRect(0,0,width,height);
  const padL=35*scale,padR=8*scale,padT=15*scale,padB=22*scale;
  const graphH=height-padT-padB,graphW=width-padL-padR;
  const all=samples.flatMap(x=>x.filter(v=>Number.isFinite(v)));
  const lo=Math.max(0,Math.min(2,...all)-0.3),hi=Math.max(6.5,Math.max(7,...all)+0.3);
  c.font=`${11*scale}px sans-serif`;c.textBaseline='middle';
  for(let i=0;i<5;i++){
    const y=padT+graphH*i/4;const val=hi-(hi-lo)*i/4;
    c.strokeStyle='#dbe7f1';c.beginPath();c.moveTo(padL,y);c.lineTo(width-padR,y);c.stroke();
    c.fillStyle='#7790a6';c.fillText(val.toFixed(1),4*scale,y);
  }
  const colors=['#346db0','#2a9774','#b87439'];
  colors.forEach((col,k)=>{
    c.strokeStyle=col;c.lineWidth=2.1*scale;c.beginPath();let begun=false;
    samples.forEach((sample,i)=>{
      const v=sample[k];if(typeof v!=='number'||!Number.isFinite(v)){begun=false;return}
      const x=padL+(samples.length<2?0:i/(samples.length-1))*graphW;
      const y=padT+(hi-v)/(hi-lo)*graphH;
      if(!begun){c.moveTo(x,y);begun=true}else c.lineTo(x,y);
    });c.stroke();
  });
  c.fillStyle='#8296aa';c.fillText('mA',4*scale,10*scale);
}
function makeCell(text,cls){const td=document.createElement('td');td.textContent=text;if(cls)td.className=cls;return td}
function tableRow(name,adc,ma,v,raw,quality){
 const tr=document.createElement('tr');
 const parts=[name,adc?'OK':'FAULT',fmt(ma,3)+' mA',fmt(v,4)+' V',String(raw),quality?'NOMINAL':'CHECK LOOP'];
 parts.forEach((x,i)=>tr.appendChild(makeCell(x,(i===5)?(quality?'good':'bad'):'')));
 return tr;
}
function presentStatus(s){
  csrf=s.csrf;
  $('device-status').textContent=s.mqtt_connected?'Online · MQTT aktif':s.sta_online?'Wi-Fi aktif · MQTT offline':'AP mode · Wi-Fi STA offline';
  $('temp-val').textContent=s.temp.loop_ok?fmt(s.temp.ma,3)+' mA':'CHECK LOOP';
  $('pressure-val').textContent=s.pressure.loop_ok?fmt(s.pressure.bar,3)+' bar':'CHECK LOOP';
  $('level-val').textContent=s.level.loop_ok?fmt(s.level.percent,2)+' %':'CHECK LOOP';
  $('ewig-val').textContent=s.ewig.modbus_ok?'MODBUS OK':'OFFLINE';
  $('temp-qual').textContent=s.temp.loop_ok?'Sinyal nominal • belum dikonversi °C':'Periksa rangkaian sensor suhu';
  $('pressure-qual').textContent=s.pressure.loop_ok?'Estimasi • belum kalibrasi':'Sensor pressure tidak valid';
  $('level-qual').textContent=s.level.loop_ok?'Posisi arus • belum meter':'Sensor level tidak valid';
  $('wifi-state').textContent=s.sta_online?'Terhubung':'Belum terhubung';
  $('sta-ip').textContent=s.sta_ip;
  $('mqtt-state').textContent=s.mqtt_connected?'CONNECTED (TLS)':'Belum terhubung';
  $('ap-ssid').textContent=s.ap_ssid;
  const tbody=$('sensor-table');tbody.replaceChildren(
    tableRow('Suhu A0',s.temp.adc_ok,s.temp.ma,s.temp.voltage,s.temp.raw,s.temp.loop_ok),
    tableRow('Level A2',s.level.adc_ok,s.level.ma,s.level.voltage,s.level.raw,s.level.loop_ok),
    tableRow('Pressure A3',s.pressure.adc_ok,s.pressure.ma,s.pressure.voltage,s.pressure.raw,s.pressure.loop_ok)
  );
  const ew=document.createElement('tr');
  ['EWIG RS485',s.ewig.modbus_ok?'CRC OK':'TIDAK ADA RESPON','—','—','R09:'+s.ewig.raw_r09+' / R10:'+s.ewig.raw_r10,'BELUM VALIDASI NILAI'].forEach(x=>ew.appendChild(makeCell(x)));
  tbody.appendChild(ew);
  samples.push([s.temp.loop_ok?s.temp.ma:null,s.level.loop_ok?s.level.ma:null,s.pressure.loop_ok?s.pressure.ma:null]);
  if(samples.length>75)samples.shift();drawTrend();
}
async function polling(){try{const s=await api('/api/status');presentStatus(s)}catch(e){$('device-status').textContent='Koneksi HTTP terputus';console.warn(e.message)}}
async function setupDashboard(){nav();window.addEventListener('resize',drawTrend);await polling();setInterval(polling,2000)}
async function setupSettings(){
  nav();const [status,config]=await Promise.all([api('/api/status'),api('/api/config')]);csrf=status.csrf;
  $('ap-info').textContent=status.ap_ssid;
  $('ssid').value=config.ssid;
  $('ip-mode').value=config.static_ip?'static':'dhcp';
  ['ip','gateway','mask','dns'].forEach(id=>$(id).value=config[id]||'');
  // Keep broker from NVS visible even when it is not one of the presets.
  const hostSelect=$('mqtt-host');
  if(config.mqtt_host && !Array.from(hostSelect.options).some(o=>o.value===config.mqtt_host)){
    const saved=new Option('Server tersimpan — '+config.mqtt_host,config.mqtt_host);
    hostSelect.add(saved);
  }
  hostSelect.value=config.mqtt_host;
  $('mqtt-port').value=config.mqtt_port;
  $('mqtt-interval').value=config.interval_s;
  // Wi-Fi/IP UX: fields manual only appear when Static IP is selected.
  function syncIpFields(){ $('manual-ip-fields').hidden = ($('ip-mode').value !== 'static'); }
  $('ip-mode').addEventListener('change',syncIpFields);
  syncIpFields();
  // Real hardware: show only the actual Wi-Fi state supplied by /api/status.
  // Never generate a made-up STA address as the offline preview did.
  const resultPanel=$('wifi-result');
  if(status.sta_online && status.sta_ip){
    $('wifi-result-ssid').textContent=config.ssid||'—';
    $('wifi-result-mode').textContent=config.static_ip?'Static IP':'DHCP / Otomatis';
    $('wifi-result-ap').textContent=status.ap_ip||'192.168.4.1';
    $('wifi-result-sta').textContent=status.sta_ip;
    resultPanel.hidden=false;
  }else{
    resultPanel.hidden=true;
  }
  const wifi=$('wifi-form'),mqtt=$('mqtt-form'),admin=$('admin-form');
  async function bindForm(form,endpoint,message){
    form.addEventListener('submit',async ev=>{
      ev.preventDefault();toggleBusy(form,true);msg(message,'Menyimpan…');
      try{
        const result=await api(endpoint,{method:'POST',body:formBody(form)});
        msg(message,result.note||'Berhasil.');
        if(result.restart)msg(message,'Tersimpan. ESP32 restart; sambungkan ulang bila alamat IP berubah. AP: 192.168.4.1');
        else if(endpoint.endsWith('/admin'))setTimeout(()=>location.href='/login',900);
      }catch(e){msg(message,e.message,true)}finally{toggleBusy(form,false)}
    });
  }
  await bindForm(wifi,'/api/config/wifi','wifi-msg');
  await bindForm(mqtt,'/api/config/mqtt','mqtt-msg');
  await bindForm(admin,'/api/config/admin','admin-msg');
}
if(page==='login')setupLogin();
if(page==='dashboard')setupDashboard();
if(page==='settings')setupSettings().catch(e=>{console.error(e);msg('wifi-msg',e.message,true)});
