'use strict'
const $ = selector => document.querySelector(selector)
const main = $('main'), modal = $('dialog')
const paths = {
  home:'M3 10 12 3 21 10V21H15V14H9V21H3Z',
  more:'M4 5H10V11H4ZM14 5H20V11H14ZM4 15H10V21H4ZM14 15H20V21H14Z',
  settings:'M3 6H9M15 6H21M3 18H13M19 18H21M9 6a3 3 0 1 0 6 0a3 3 0 1 0-6 0M13 18a3 3 0 1 0 6 0a3 3 0 1 0-6 0',
  refresh:'M20 10A8 8 0 1 0 19 17M20 4V10H14',
  check:'M4 12 10 18 20 6',play:'M6 4 20 12 6 20Z',
  arrow:'M9 5 16 12 9 19',back:'M15 5 8 12 15 19',
  clock:'M21 12A9 9 0 1 1 3 12A9 9 0 1 1 21 12M12 7V12L16 14',
  zip:'M5 3H12L19 10V21H5ZM12 3V10H19M9 7H10M9 11H10M9 15H10',
  download:'M12 3V15M7 10L12 15 17 10M4 16V21H20V16',
  switch:'M3 7H20L16 3M21 17H4L8 21',
  usb:'M12 21V3L9 6M12 3L15 6M12 17L6 12V9M12 14L18 10V7M17 7H19V9H17Z',
  trash:'M3 6H21M6 6L7 21H17L18 6M9 5V3H15V5M10 10V17M14 10V17',
  alert:'M12 3 22 21H2ZM12 10V14M12 17V17.5',
  shield:'M12 2 4 5V12Q4 18 12 22Q20 18 20 12V5ZM8 12L11 15 16 9',
  bolt:'M14 2 4 14H11L10 22 20 10H13Z',close:'M5 5 19 19M19 5 5 19'
}
const icon = (name, cls='') => `<svg class="${cls}" aria-hidden="true" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><path d="${paths[name]}"/></svg>`
const escape = value => String(value ?? '').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]))
let language = localStorage.lang || (navigator.language.startsWith('de')?'de':'en')
let theme = localStorage.theme || 'dark'
const t = (en,de) => language==='de' ? de : en
const send = (action,value='') => window.Phone.send(action,value)
const button = (id,title,cls='secondary',symbol='',disabled=false) =>
  `<button data-do="${id}" class="${cls}" ${disabled?'disabled':''}>${symbol?icon(symbol):''}${title}</button>`
const slot = id => 'Slot '+id.toUpperCase()
const ver = v => escape(v?.split(/[-+]/)[0] || '—')
const size = n => (n/1048576).toLocaleString(language,{minimumFractionDigits:2,maximumFractionDigits:2})+' MB'
const other = id => id==='a'?'b':'a'
const labels = () => ({home:t('Home','Start'),more:t('More','Mehr'),settings:t('Settings','Einstellungen'),
  READY:t('Ready','Bereit'),PROVEN:t('Proven','Bewährt'),TESTING:t('Testing','Testlauf'),
  BROKEN:t('Broken · won’t start','Defekt · startet nicht'),EMPTY:t('Empty','Leer'),
  snapshots:t('Snapshots','Sicherungen'),history:t('Change history','Änderungsverlauf'),
  guided:t('Replace the running build','Laufende Version ersetzen'),
  switch:t('Change startup slot','Startslot wechseln'),logs:t('Download & share logs','Protokolle teilen'),
  repair:t('Repair USB link','USB-Verbindung reparieren'),disable:t('Disable USB & remove key','USB aus und Schlüssel löschen'),
  uninstall:t('Uninstall AACP','AACP deinstallieren'),forget:t('Forget host key','Hostschlüssel vergessen'),
  cancel:t('Cancel','Abbrechen'),retry:t('Retry','Erneut versuchen'),pick:t('Choose release ZIP','Release-ZIP wählen'),
  network:t('Use Wi-Fi or Ethernet','WLAN oder Ethernet nutzen'),back:t('Back','Zurück')})
let page='home', unit, zip, target, busy=true, issue, config={}, expected, restart=false, manual=false, progress
let timer, notice, reviewOnConnect=false, retrySlot
const route = () => unit?.route==='Wi-Fi'?t('Wi-Fi','WLAN'):unit?.route==='Network'?t('Network','Netzwerk'):escape(unit?.route)
const connected = () => unit?t('Connected via ','Verbunden über ')+route():busy?t('Connecting…','Verbinden…'):t('Not connected','Nicht verbunden')
function toast(message) {
  clearTimeout(notice)
  $('#live').textContent=message
  notice=setTimeout(()=>$('#live').textContent='',3200)
}
function details(detail) {
  return `<details><summary>Details</summary><pre>${escape(detail)}</pre>${button('copy',t('Copy details','Details kopieren'),'text')}</details>`
}
function dialog(title,body,buttons) {
  modal.innerHTML=`<section><h2 id="title">${title}</h2>${body}${buttons}${button('close',labels().cancel,'text')}</section>`
  modal.showModal()
}
function buildName(data) {
  if(!data?.version)return ''
  const matched=!data.name&&Object.hasOwn(config.matches||{},data.version)&&config.matches[data.version]
  const source=presets().find(item=>item.repo===(data.repo||matched))
  let name=source?.[language]||data.name
  if(name==='Local ZIP')name=t('Local ZIP','Lokale ZIP')
  if(!name)name=t('Installed outside Companion','Außerhalb von Companion installiert')
  const hint=matched?t('(matched by version)','(anhand der Version zugeordnet)'):''
  return `<small class="build" title="${escape(name)}">${escape(name)}</small>${hint?`<small>${hint}</small>`:''}`
}
function card(id) {
  const data=unit?.[id], next=unit?.target===id, running=unit?.running===id
  const boot=unit&&!['EMPTY','BROKEN'].includes(unit[unit.selected].health)?unit?.selected:unit?other(unit.selected):null
  const starts=boot===id&&!['EMPTY','BROKEN'].includes(data?.health)
  const state=(symbol,text,style='')=>`<div class="state ${style}">${icon(symbol)}${text}</div>`
  const health=data?.health
  const color=health==='BROKEN'?'bad':health==='TESTING'?'warn':health==='PROVEN'?'good':'muted'
  return `<article aria-label="${slot(id)}" class="card slot ${next?'next':''}">
    <div class="spread"><span class="letter">${id.toUpperCase()}</span><span class="label">${slot(id)}</span></div>
    <div class="version">${health==='EMPTY'?labels().EMPTY:ver(data?.version)}${buildName(data)}</div>
    <div>${running?state('play',t('Running now','Läuft jetzt'),'blue'):''}
    ${starts?state('clock',t('Starts next','Nächster Start')):''}
    ${!data?`<small>${busy?t('Reading…','Lese…'):t('Unavailable','Nicht verfügbar')}</small>`:health==='EMPTY'?'':state(health==='BROKEN'?'alert':health==='TESTING'?'clock':'shield',labels()[health],color)}</div>
    ${next?`<div class="foot state good">${icon('download')}${t('Next install','Nächstes Update')}</div>`:''}</article>`
}
function connection() {
  return `<div class="hero ${unit?'':'off'}"><svg class="unit" aria-hidden="true" viewBox="0 0 200 150"><use href="#unit"/></svg>
    <div role="status" class="badge"><span class="dot"></span>${connected()}</div>
    <h1>${t('Head unit','Headunit')}</h1>
    <p>${unit?(unit.aa?t('Android Auto running','Android Auto aktiv'):t('Android Auto inactive','Android Auto inaktiv')):busy?t('Checking USB and network','Prüfe USB und Netzwerk'):t('Check your cable or network.','Kabel oder Netzwerk prüfen.')}</p></div>`
}
function home() {
  const offer=available&&unit&&!zip
  return `<section class="home">${connection()}
    <div class="stack slotGroup"><h2 class="homeTitle">${t('AACP slots','AACP-Slots')}</h2><div class="slots">${card('a')}${card('b')}</div></div>
    <div class="call">
    ${issue?.code==='changed'||issue?.code==='login'?problem():''}
    ${!unit&&issue?.portBusy?`<p class="warn" role="alert">${t('Another app, such as Kern, is using the USB link. Close it, then tap Retry.','Eine andere App wie Kern nutzt die USB-Verbindung. Schließe sie und tippe auf „Erneut versuchen“.')}</p>`:''}
    ${!unit&&!busy?button('connect',labels().retry,'secondary','refresh')+button('help',t('Why can’t I connect?','Warum klappt die Verbindung nicht?'),'text'):''}
    ${expected && (unit||expected.restoreId) ? tracking():''}
    <div id="appStatus">${appCard()}</div>
    ${update()}
    ${button(zip?'review':'pick',zip?t('Review ','Prüfen · ')+ver(zip.version):offer||remoteIssue?pickInstead():labels().pick,offer?'text':'primary','zip',!!zip&&!unit)}
    ${zip?button('pick',labels().pick,'text'):`<small class="center">${t('Use the Python installer ZIP from Releases.','Python-Installer-ZIP aus „Releases“ verwenden.')}</small>`}
    </div></section>`
}
function versionLabel(kind) {
  if(kind==='a'||kind==='b')return t('Same as ','Wie ')+slot(kind)
  return {older:t('Older','Älter'),newer:t('Newer','Neuer'),same:t('Same version','Gleiche Version'),
    between:t('Between slots','Zwischen beiden Versionen'),unknown:'—'}[kind]
}
function review() {
  const keep=other(target), fallback=unit[keep], available=!['EMPTY','BROKEN'].includes(fallback.health)
  const kind=relation(zip.version,unit)
  const older=kind==='older'
  const reinstall=kind==='a'||kind==='b'
  const action=older?t('Install older build into ','Ältere Version installieren in '):
    reinstall?t('Reinstall in ','Erneut installieren in '):t('Install into ','Installieren in ')
  const current=unit.running===keep?t(', running',', läuft'):''
  const sentence=available?t(`${slot(keep)} (${ver(fallback.version)}${current}) stays as your fallback.`,`${slot(keep)} (${ver(fallback.version)}${current}) bleibt als Rückfalloption erhalten.`):t(`${slot(keep)} has no usable fallback.`,`${slot(keep)} ist als Rückfalloption nicht verfügbar.`)
  return `<section><h1>${t('Review update','Update prüfen')}</h1>
  <div class="card stack"><div class="label good">${zip.files} ${t('files verified','Dateien geprüft')} · ${size(zip.bytes)}</div>
  <h2>${t(`Installing ${ver(zip.version)} into ${slot(target)}.`,`Installation von ${ver(zip.version)} in ${slot(target)}.`)}</h2>
  ${older?`<strong class="warn">${unit.a.version&&unit.b.version?
    t('This is older than both installed versions.','Diese Version ist älter als beide installierten Versionen.'):
    t('This is older than the installed version.','Diese Version ist älter als die installierte Version.')}
    ${available&&unit.running===keep?t('Your running slot stays as the fallback.','Der laufende Slot bleibt als Rückfalloption erhalten.'):''}</strong>`:''}
  ${older&&available&&unit.running===keep?'':`<p>${sentence}</p>`}
  ${['a','b'].map(id=>`<div class="spread"><span class="slotBuild">${slot(id)} · ${ver(unit[id].version)}${buildName(unit[id])}</span><b class="blue">${unit[id].version?versionLabel(compare(zip.version,unit[id].version)):labels().EMPTY}</b></div>`).join('')}
  </div><div class="card stack"><div class="row good">${icon('shield')} <b>${zip.checked?t('ZIP checksum matched','ZIP-Prüfsumme stimmt'):t('Payload hashes matched','Datei-Prüfsummen stimmen')}</b></div>
  <small>${t('Releases are unsigned. Only install ZIPs from sources you trust.','Releases sind unsigniert. Installiere nur ZIPs aus vertrauenswürdigen Quellen.')}</small>
  ${zip.checked?'':button('sums',t('Check SHA256SUMS.txt · optional','SHA256SUMS.txt prüfen · optional'),'secondary')}
  <details><summary>${t('Full version','Vollständige Version')}</summary><p>${escape(zip.version)}</p></details></div>
  ${expected?.guide?button('home',t('Back to guided install','Zur geführten Installation'),'primary'):
    button('install',action+slot(target),'primary','download',busy||target===unit.running)}
  ${canGuide()&&(fromMore||!usableSlot(other(unit.running)))?button('guided',labels().guided,'secondary warn','alert'):''}
  ${button('home',labels().cancel,'text')}</section>`
}
function progressView() {
  const p=progress
  const steps={snapshot:t('Saving snapshot','Sicherung wird erstellt'),check:t('Checking head unit','Headunit prüfen'),mark:t('Marking slot','Slot markieren'),files:t('Verifying files','Dateien prüfen'),commit:t('Activating slot','Slot aktivieren'),loader:t('Updating loader','Loader aktualisieren'),finish:t('Finishing…','Abschließen…')}
  const n=Math.min(p.step==='finish'?99:96,Math.round(100*p.bytes/Math.max(p.size,1)))
  return `<section class="progress"><svg class="ring" viewBox="0 0 180 180" role="progressbar" aria-label="${steps[p.step]}" aria-valuenow="${n}">
  <circle cx="90" cy="90" r="80"/><circle cx="90" cy="90" r="80" pathLength="100" stroke-dasharray="100" stroke-dashoffset="${100-n}" transform="rotate(-90 90 90)"/>
  <text x="90" y="94">${n}%</text><text x="90" y="116">${size(p.bytes)}</text></svg>
  <div class="stack center"><h1>${steps[p.step]}</h1><p aria-live="polite">${t(`${p.count} of ${p.total} files verified`,`${p.count} von ${p.total} Dateien geprüft`)}</p>
  <p>${t('Stay connected until the update finishes.','Bis zum Ende des Updates verbunden bleiben.')}</p>
  ${button('cancel',p.commit?steps.finish:labels().cancel,'secondary','',p.commit)}</div></section>`
}
let available, remoteIssue, checking=true, download, pollId, busyLabel=''
const pickInstead = () => t('Choose a ZIP instead','Stattdessen ZIP wählen')
let customSource=false, versions=[]
const presets=()=>config.sources||[]
const preset=()=>presets().find(item=>item.repo===config.repo)
const otherVersions=()=>t('Other versions…','Weitere Versionen…')
function unavailable(issue) {
  const time=new Date(issue.until).toLocaleTimeString(language,{hour:'2-digit',minute:'2-digit',hour12:false})
  return `<small class="center">${issue.until>Date.now()?t('GitHub asked us to wait until ','GitHub bittet um Geduld bis ')+time:t('Update check unavailable. You can still use a ZIP.','Update-Prüfung nicht verfügbar. ZIPs funktionieren offline.')}</small>`
}
function update() {
  if(!unit)return remoteIssue?unavailable(remoteIssue):''
  const source=preset()?.[language]||config.repo
  const chip=button('picker',t('From ','Von ')+escape(source),'badge','switch')
  const kind=available&&relation(available.version,unit)
  const newer=kind==='newer'
  const current=['a','b','older','between'].includes(kind)
  return `<div class="card stack update">${chip}
  ${checking?t('Checking…','Prüfe…'):remoteIssue?unavailable(remoteIssue):available?`
  <h3 class="row ${newer?'good':''}">${newer?icon('bolt')+t('Update available: ','Update verfügbar: '):''}${escape(available.version)}</h3>
  <small>${versionLabel(kind)}</small>
  ${available.notes?`<details><summary>${t('Release notes','Versionshinweise')}</summary><pre>${escape(available.notes)}</pre></details>`:''}
  ${button('download',t('Download','Herunterladen')+' · '+size(available.size),newer&&!zip?'primary':'secondary','download')}`:''}
  ${button('versions',(current?t('You’re up to date · ','Du bist auf dem neuesten Stand · '):'')+otherVersions(),'text','',checking)}
  </div>`
}
function showVersions(msg) {
  if(!modal.open||!$('#listing'))return
  versions=msg.rows||[]
  $('#listing').innerHTML=msg.error?unavailable(msg):versions.map((item,i)=>
    button('version-'+i,`<span>${escape(item.version)} · ${versionLabel(relation(item.version,unit))}
      <small>${[escape(item.date),item.preview?t('Pre-release','Vorabversion'):'',size(item.size)].filter(Boolean).join(' · ')}</small></span>`,'secondary choice','download')
  ).join('')||t('No compatible releases found.','Keine passenden Versionen gefunden.')
}
function startDownload(item) {
  zip=null
  selectedVersion=item.version
  download={count:0,total:item.size}
  go('downloading')
  send('download',item.id||item.version)
}
function checkSource(repo,preview) {
  config.preview=preview
  checking=true;remoteIssue=null;available=null
  send('source',JSON.stringify({repo,preview}))
  render()
}
function sourcePicker() {
  const custom=customSource||!preset()
  const choices=presets().map((item,i)=>{
    const active=!custom&&item===preset()
    return button('preset-'+i,`<span>${escape(item[language])}<small>${escape(item.repo)}</small>
      ${item.subtitle?`<small>${escape(item.subtitle[language])}</small>`:''}</span>`,
      'secondary choice'+(active?' selected':''),active?'check':'',checking)
  }).join('')
  return `<div id="sources" class="card stack"><h2>${t('Release source','Release-Quelle')}</h2>
  ${choices}${button('custom',t('Custom…','Eigene Quelle…'),'secondary choice'+(custom?' selected':''),custom?'check':'',checking)}
  ${custom?`<label>GitHub<input id="repo" autocapitalize="none" spellcheck="false" value="${escape(config.repo)}"></label>`:''}
  <label class="row"><input type="checkbox" id="preview" ${config.preview?'checked':''} ${checking?'disabled':''}>${t('Include pre-releases','Vorabversionen einschließen')}</label>
  ${button('source',t('Check now','Jetzt prüfen'),'secondary','refresh',checking)}
  ${checking?t('Checking…','Prüfe…'):remoteIssue?unavailable(remoteIssue)+details(remoteIssue.detail):available?`<small>${escape(available.version)}</small>`:''}</div>`
}
let rows=[], restoreId='', fromMore=false, guidedTarget='', selectedVersion=''
const usableSlot=id=>!['EMPTY','BROKEN'].includes(unit[id].health)
const canGuide=()=>!busy&&['a','b'].includes(unit?.running)&&!expected?.guide
const restoreLabel=()=>t('Restore snapshot','Sicherung wiederherstellen')
const recoveryButton=id=>id?button('recover',restoreLabel(),'secondary','clock',!unit||busy):''
function records() {
  const snapshots=page==='snapshots'
  const actions={install:t('Installation','Installation'),switch:t('Startup slot change','Startslot gewechselt'),
    restore:t('Restore','Wiederherstellung'),uninstall:t('Uninstall','Deinstallation')}
  return `<section><h1>${labels()[page]}</h1>
    ${snapshots?`<p>${t('Saved on this phone before each change. Passwords and keys are excluded.','Vor jeder Änderung auf diesem Telefon gespeichert. Passwörter und Schlüssel sind ausgeschlossen.')}</p>`:''}
    ${rows.map((row,i)=>{
      const time=new Date(row.at).toLocaleString(language,{dateStyle:'medium',timeStyle:'short'})
      const title=actions[row.action]||'—'
      const description=snapshots?t('Before '+title.toLowerCase(),'Vorher · '+title):title
      const build=row.name==='Local ZIP'?t('Local ZIP','Lokale ZIP'):presets().find(p=>p.en===row.name)?.[language]||row.name
      return `<div class="card stack"><small>${time}${snapshots?' · '+(row.bytes<1024?row.bytes+' B':size(row.bytes)):''}</small>
      <h2>${description}</h2>
      <div>${slot(row.slot)} · ${ver(row.version)}<small class="build">${escape(build)||t('Source unknown','Quelle unbekannt')}</small></div>
      ${row.success===false?`<strong class="warn">${t('Interrupted','Unterbrochen')}</strong>`:''}
      ${snapshots?button('restore-'+i,t('Restore','Wiederherstellen'),'secondary','clock',!unit):''}</div>`
    }).join('')||`<p>${t('No entries yet.','Noch keine Einträge.')}</p>`}
    ${button('more',labels().back,'text')}</section>`
}
function askRestore(id) {
  restoreId=id
  confirmAction('restore',t('Restore the saved files and startup slot? Keep the car powered and connected.',
    'Gesicherte Dateien und Startslot wiederherstellen? Stromversorgung und Verbindung aufrechterhalten.'),restoreLabel())
}
function askGuided() {
  guidedTarget=unit.running
  const spare=other(guidedTarget)
  const first=usableSlot(spare)?t('First start ','Zuerst starten mit ')+slot(spare)+'.':
    t(`First install this build in ${slot(spare)} and start it. Both slots will have the same build.`,
      `Zuerst diese Version in ${slot(spare)} installieren und starten. Danach haben beide Slots dieselbe Version.`)
  confirmAction('guided',first+' '+t(`Once it is proven, replace the running build in ${slot(guidedTarget)}. Each step starts with a snapshot.`,
    `Sobald sie sich bewährt hat, wird die aktuell laufende Version in ${slot(guidedTarget)} ersetzt. Vor jedem Schritt wird eine Sicherung angelegt.`),labels().guided)
}
function more() {
  const network=unit&&unit.route!=='USB'
  const item=(id,symbol,ok=true)=>button(id,labels()[id]+icon('arrow'),'item',symbol,!unit||!ok)
  return `<section><h1>${labels().more}</h1>
  <div class="badge">${connected()}</div><div class="card list">${item('switch','switch',unit&&!['EMPTY','BROKEN'].includes(unit[other(unit.selected)].health))}${item('logs','download')}</div>
  <div class="card list">${button('snapshots',labels().snapshots+icon('arrow'),'item','shield')}${button('history',labels().history+icon('arrow'),'item','clock')}</div>
  ${canGuide()?button('guidedMore',labels().guided,'secondary warn','alert'):''}
  <h2>${t('USB link','USB-Verbindung')}</h2><div class="card stack">
  <p>${unit?.route==='USB'?t('USB active','USB aktiv'):escape(unit?.usb)||t('No status reported','Kein Status gemeldet')}</p>
  <small>${t('Enable USB debugging and start Android Auto. Approve only your own head unit. Repair and removal require Wi-Fi or Ethernet.','USB-Debugging aktivieren, Android Auto starten und nur die eigene Headunit erlauben. Reparatur und Entfernen erfordern WLAN oder Ethernet.')}</small>
  ${network?'':button('network',labels().network)}
  ${button('repair',labels().repair,'secondary','usb',!network)}${button('disable',labels().disable,'text','',!network)}</div>
  <h3 class="bad">${t('Danger zone','Gefahrenbereich')}</h3>${button('uninstall',labels().uninstall,'secondary bad','trash',!network)}</section>`
}
let appUpdate={}
function appCard() {
  const {status,version,percent}=appUpdate
  const message={
    checking:t('Checking for app updates…','Suche nach App-Updates…'),
    missing:t('No Companion release found.','Keine Companion-Version gefunden.'),
    current:t('Companion is up to date.','Companion ist aktuell.'),
    available:t('Companion '+escape(version)+' available','Companion '+escape(version)+' verfügbar'),
    source:t('Enter a GitHub owner/repository.','GitHub-Quelle als Inhaber/Repository eingeben.'),
    check:t('Couldn’t check Companion releases. Check the source and connection.','Companion-Versionen nicht abrufbar. Quelle und Verbindung prüfen.'),
    limit:t('GitHub rate limit reached. Try again later.','GitHub-Limit erreicht. Später erneut versuchen.'),
    download:t('Downloading Companion','Companion wird geladen')+' · '+percent+'%',
    permission:t('Allow Companion to install unknown apps so Android can open the update. Then return and tap Update again.','Erlaube Companion, unbekannte Apps zu installieren. Kehre dann zurück und tippe erneut auf Aktualisieren.'),
    confirm:t('Confirm the update in Android.','Update in Android bestätigen.'),
    cancelled:t('App update cancelled.','App-Update abgebrochen.'),
    failed:t('Couldn’t download or install Companion. Check for updates again.','Companion konnte nicht geladen oder installiert werden. Erneut nach Updates suchen.'),
    checksum:t('APK checksum mismatch. File deleted.','APK-Prüfsumme falsch. Datei gelöscht.'),
    package:t('Invalid APK or wrong package name.','Ungültige APK oder falscher Paketname.'),
    signature:t('APK signing certificates don’t match.','Signaturzertifikate der APK stimmen nicht überein.'),
    versionCode:t('APK version code must be higher.','Der Versionscode der APK muss höher sein.')
  }[status]
  if(!message||page==='home'&&['current','checking','source','check','limit','missing'].includes(status))return ''
  const install=button('appInstall',t('Update','Aktualisieren'),'primary')
  return `<div class="appCard ${status==='available'?'spread':'stack'}" role="status"><b>${message}</b>
    ${status==='download'?`<progress value="${Number(percent)}" max="100"></progress>`:''}
    ${status==='permission'?button('appPermission',t('Open Android settings','Android-Einstellungen öffnen')):''}
    ${status==='confirm'?button('appCancel',labels().cancel):''}
    ${['available','permission','cancelled'].includes(status)&&version?install:''}</div>`
}
function settings() {
  const save=t('Save','Speichern')
  return `<section><h1>${labels().settings}</h1>
  <div class="card stack"><label>${t('Language','Sprache')}<select id="lang"><option value="en">English</option><option value="de" ${language==='de'?'selected':''}>Deutsch</option></select></label>
  <label>${t('Theme','Design')}<select id="theme"><option value="dark">${t('Dark','Dunkel')}</option><option value="light" ${theme==='light'?'selected':''}>${t('Light','Hell')}</option></select></label></div>
  ${sourcePicker()}
  <div class="card stack"><label>${t('Companion updates from','Companion-Updates von')}<input id="appRepo" autocapitalize="none" spellcheck="false" value="${escape(config.appRepo||'willytheazn/nbt-aacp')}"></label>
  <label class="row"><input type="checkbox" id="appAuto" ${config.appAuto===false?'':'checked'}>${t('Check for app updates automatically','Automatisch nach App-Updates suchen')}</label>
  ${button('appCheck',t('Check for app updates','Nach App-Updates suchen'),'secondary','refresh',appUpdate.busy)}
  <div id="appStatus">${appCard()}</div></div>
  <div class="card stack"><label>${t('Head unit address','Adresse der Headunit')}<input id="address" autocomplete="off" autocapitalize="none" value="${escape(config.address)}"></label>
  ${button('address',save)}
  <label>${t('Custom password','Eigenes Passwort')}<input id="password" type="password" autocomplete="off" placeholder="${config.custom?t('Override saved','Gespeichert'):t('Factory default','Werkseinstellung')}"></label>
  <small>${t('Leave blank and save to restore the factory default.','Leer speichern, um das Werkspasswort zu nutzen.')}</small>
  ${button('password',t('Save password','Passwort speichern'))}
  <b>SSH · ${t('Host key','Hostschlüssel')}</b><div class="fingerprint">${escape(config.pin||'—')}</div>${button('forget',labels().forget,'secondary bad','',!config.pin)}</div></section>`
}
function tracking() {
  const id=expected.target
  const active=unit?.running===id && unit.bootVersion===expected.version && unit[id].version===expected.version
  const proven=active&&unit[id].health==='PROVEN'&&unit.selected===id
  const failed=restart&&unit&&!active&&unit[id].health==='BROKEN'
  const line=failed?t('Startup failed','Start fehlgeschlagen'):active?t(`${slot(id)} is running`,`${slot(id)} läuft`):restart?t('Waiting for ','Warte auf ')+slot(id):t('Restart to use ','Neustart für ')+slot(id)
  return `<div class="card stack"><h2 class="row ${failed?'bad':'good'}">${icon(active?'check':'clock')}${line}</h2>
    <p>${proven?labels().PROVEN:active?t('Testing · Proven after about two minutes.','Testlauf · Nach etwa zwei Minuten bewährt.'):manual?t('Hold the power button for about 30 seconds.','Ein/Aus etwa 30 Sekunden gedrückt halten.'):t('Keep your phone connected.','Telefon verbunden lassen.')}</p>
    ${!active&&!restart?button('restart',t('Restart head unit now','Headunit jetzt neu starten'),'primary','refresh'):''}
    ${!proven?recoveryButton(expected.restoreId):''}
    ${!unit&&expected.restoreId?`<small>${t('Reconnect to restore. Try Wi-Fi or Ethernet if USB is unavailable.','Zum Wiederherstellen erneut verbinden. Falls USB ausfällt, WLAN oder Ethernet nutzen.')}</small>`:''}
    ${proven&&expected.guide?(config.staged?button('resume',t('Continue with ','Weiter mit ')+slot(expected.guide),'primary','download',busy):
      `<p>${t('Choose the same ZIP again to continue.','Zum Fortfahren dieselbe ZIP erneut wählen.')}</p>`):''}
    ${proven||failed||expected.guide?button('confirmed',expected.guide||failed?t('End tracking','Überwachung beenden'):t('Done','Fertig'),expected.guide?'text':'primary'):''}</div>`
}
function done() {
  return `<section><h1>${restart?t('Reconnecting…','Erneut verbinden…'):expected.guide?labels().guided:t('Update installed','Update installiert')}</h1>
    <p>${ver(expected.version)} · ${slot(expected.target)}</p>${tracking()}
    ${button('home',restart?labels().home:t('Later','Später'),'text')}</section>`
}
function problem() {
  const code=issue.code
  let message={
    changed:t('SSH host key changed. Connection refused. Verify the key before resetting trust.','SSH-Hostschlüssel geändert. Verbindung abgelehnt. Vor dem Zurücksetzen prüfen.'),
    login:t('Login failed. Check the custom password in Settings.','Anmeldung fehlgeschlagen. Passwort in den Einstellungen prüfen.'),
    zip:t('ZIP rejected. Choose an intact release for the slots layout.','ZIP abgelehnt. Intaktes Release mit Slot-Layout wählen.'),
    sums:t('Checksum failed. Choose the ZIP and matching SHA256SUMS.txt again.','Prüfsumme falsch. ZIP und passende SHA256SUMS.txt erneut wählen.'),
    install:issue.commit?t('The connection or install failed while finishing. Check both slots before retrying.','Fehler beim Abschließen. Vor dem nächsten Versuch beide Slots prüfen.'):t('Install interrupted. A marked slot cannot start halfway through a write. Reconnect to retry the same slot.','Installation unterbrochen. Ein markierter Slot startet nicht. Erneut verbinden und denselben Slot wiederholen.'),
    cancelled:t('Cancelled. Check both slots before trying again.','Abgebrochen. Vor einem neuen Versuch beide Slots prüfen.'),
    download:issue.detail.includes('SHA-256')?t('Checksum mismatch. The download was deleted.','Prüfsumme falsch. Download gelöscht.'):t('Download failed. Check your connection or choose a ZIP.','Download fehlgeschlagen. Verbindung prüfen oder ZIP wählen.')
  }[code]||t('Could not finish. Check the connection and try again.','Vorgang fehlgeschlagen. Verbindung prüfen und erneut versuchen.')
  return `<div class="card stack"><h2 class="row bad">${icon('alert')}${t('Action needed','Bitte prüfen')}</h2><p>${message}</p>${details(issue.detail)}</div>`
}
function errorView() {
  return `<section>${problem()}${issue.code==='download'?update()+button('pick',pickInstead()):issue.code==='install'?button('retry',labels().retry,'primary'):''}
    ${button('home',labels().home)}${button('settings',labels().settings,'text')}</section>`
}
function downloading() {
  return `<section><h1>${t('Downloading release','Release wird geladen')}</h1><div class="card stack">
  <h2>${escape(selectedVersion)}</h2><progress aria-label="Download" value="${download.count}" max="${download.total}"></progress>
  <p>${size(download.count)} / ${size(download.total)}</p><small>${t('Checking ZIP and payload hashes before review.','ZIP und Datei-Prüfsummen werden vor der Vorschau geprüft.')}</small></div></section>`
}
function render() {
  document.documentElement.lang=language
  document.documentElement.className=theme
  const tabs=['home','more','settings']
  const nav=tabs.includes(page)
  $('header').innerHTML=`<svg aria-hidden="true" viewBox="0 0 108 108"><use href="#brand"/></svg>AACP Companion${page==='home'?`<button data-do="refresh" aria-label="${t('Refresh','Aktualisieren')}" ${busy?'disabled':''}>${icon('refresh',busy?'spin':'')}</button>`:''}`
  $('nav').innerHTML=nav?tabs.map(id=>`<button data-do="${id}" ${page===id?'aria-current="page"':''}>${icon(id)}${labels()[id]}</button>`).join(''):''
  const views={snapshots:records,history:records,home,more,settings,review,done,progress:progressView,error:errorView,downloading,
    wait:()=>`<section class="center" role="status">${icon('refresh','spin')}<h2>${busyLabel}</h2></section>`}
  const old=$('.ring circle+circle')?.getAttribute('stroke-dashoffset')
  main.innerHTML=views[page]()
  const ring=$('.ring circle+circle')
  if(ring&&old){
    const value=ring.getAttribute('stroke-dashoffset')
    ring.setAttribute('stroke-dashoffset',old)
    ring.getBoundingClientRect()
    ring.setAttribute('stroke-dashoffset',value)
  }
}
function go(to) {
  if(!['home','done','more'].includes(to))clearTimeout(timer)
  page=to
  render()
  window.scrollTo(0,0)
  main.firstChild?.classList.add('appear')
}
function wait(label) {
  busyLabel=label||t('Please wait…','Bitte warten…')
  go('wait')
}
function connect(action='connect') {
  busy=true
  clearTimeout(timer)
  if(page==='home'&&!unit)render()
  send(action)
}
function schedule() {
  clearTimeout(timer)
  if(!['home','done','more'].includes(page)||busy||['changed','login'].includes(issue?.code))return
  timer=setTimeout(()=>{
    if(!document.hidden&&['home','done','more'].includes(page)&&!busy&&!modal.open) connect(unit?'refresh':'connect')
    else schedule()
  },restart?4500:unit?20000:10000)
}
function showReview() {
  if(!unit){reviewOnConnect=true;go('home');if(!busy&&!['changed','login'].includes(issue?.code))connect();return}
  target=retrySlot&&retrySlot!==unit.running?retrySlot:unit.target
  retrySlot=null
  go('review')
}
function install(options={}) {
  clearTimeout(timer)
  progress={count:0,bytes:0,step:'check',total:zip?.files||1,size:zip?.bytes||1}
  go('progress')
  send('haptic')
  send('install',JSON.stringify({target,version:options.resume?config.candidate:zip.version,running:['a','b'].includes(unit.running)?unit.running:'',...options}))
}
function prefs() {
  send('theme',theme)
  send('language',language)
}
window.receive = msg => {
  if(msg.matches)config.matches=msg.matches
  switch(msg.type) {
    case 'appUpdate':
      appUpdate=msg
      if($('#appStatus'))$('#appStatus').innerHTML=appCard()
      if($('[data-do="appCheck"]'))$('[data-do="appCheck"]').disabled=!!msg.busy
      break
    case 'appBusy':
      go(zip?'review':'home')
      toast(t('Wait for the Companion update to finish.','Bitte warte, bis das Companion-Update abgeschlossen ist.'))
      break
    case 'working':wait();break
    case 'history':case 'snapshots': rows=msg.rows;go(msg.type);break
    case 'config':
      config=msg
      expected=msg.expected?{target:msg.expected,version:msg.version,restoreId:msg.restoreId,guide:msg.guide}:null
      if(page==='settings'&&!document.activeElement.matches('input,select'))render()
      break
    case 'status':
      busy=false;unit=msg;issue=null
      if(reviewOnConnect&&zip){reviewOnConnect=false;showReview();break}
      if(expected&&msg.running===expected.target&&msg.bootVersion===expected.version&&msg[msg.running].version===expected.version) {
        if(restart){restart=false;go('home');send('haptic')}
      }
      if(['home','more','done'].includes(page))render()
      schedule()
      break
    case 'versions':if(page==='home')render();showVersions(msg);break
    case 'available':case 'unavailable':
      checking=false
      available=msg.type==='available'?msg:null
      remoteIssue=available?null:msg
      if(page==='home'||(page==='settings'&&!document.activeElement.matches('input,select')))render()
      break
    case 'downloading': download=msg;if(page==='downloading')render();else go('downloading');break
    case 'zip':
      zip=msg;retrySlot=null;reviewOnConnect=false
      if(zip.checked)send('haptic')
      showReview()
      break
    case 'progress':
      if(msg.step!==progress?.step)send('haptic')
      progress=msg
      if(page!=='progress')go('progress');else render()
      break
    case 'done':
      fromMore=false;expected=msg;zip=null;restart=false;manual=false
      send('haptic');go('done');connect('refresh')
      break
    case 'restart':
      unit=null;restart=true;manual=msg.manual;busy=false
      go('done');schedule()
      break
    case 'complete':
      if(['restore','switch','uninstall'].includes(msg.action)){expected=null;restart=false}
      if(msg.action==='restore')toast(t('Snapshot restored. Restart the head unit.','Sicherung wiederhergestellt. Headunit neu starten.'))
      else if(msg.action==='logs')send('share')
      if(msg.action==='repair')toast(t('Restart, then allow USB debugging.','Neu starten und USB-Debugging erlauben.'))
      else toast(t('Done','Fertig'))
      if(['address','password','forget'].includes(msg.action))unit=null
      go('home');connect(unit?'refresh':'connect')
      break
    case 'dismiss':if(zip&&unit)showReview();else go('home');schedule();break
    case 'error':
      busy=false;issue=msg
      if(['zip','sums','download'].includes(msg.action)){zip=null;go('error');break}
      unit=null
      if(msg.action==='install')retrySlot=target
      if(msg.action==='restart'&&expected){restart=true;go('done');schedule();break}
      if(['refresh','connect'].includes(msg.action)&&['home','more','done','settings','wait','downloading'].includes(page)) {
        if(!['settings','wait','downloading'].includes(page))render()
        if(msg.code==='changed'||msg.code==='login')go('error')
        schedule()
      } else go('error')
      break
  }
}
window.goBack=()=>{
  if(modal.open){modal.close();return true}
  if(['progress','wait','downloading'].includes(page))return true
  if(page==='home')return false
  go('home');schedule();return true
}
document.addEventListener('change',e=>{
  if(e.target.id==='preview'&&!$('#repo')){checkSource(config.repo,e.target.checked);return}
  if(e.target.id==='appAuto'){config.appAuto=e.target.checked;send('appAuto',String(config.appAuto));return}
  if(e.target.id==='theme')theme=localStorage.theme=e.target.value
  else if(e.target.id==='lang')language=localStorage.lang=e.target.value
  else return
  prefs();render()
})
function confirmAction(id,text,label=labels()[id],danger=false) {
  dialog(label,'<p>'+text+'</p>',button('yes-'+id,label,danger?'primary danger':'primary'))
}
document.addEventListener('click',e=>{
  const id=e.target.closest('button')?.dataset.do
  if(!id)return
  if(modal.open&&id!=='copy')modal.close()
  if(id.startsWith('restore-')){askRestore(rows[Number(id.slice(8))].id);return}
  if(id.startsWith('preset-')){
    const item=presets()[Number(id.slice(7))]
    customSource=false
    checkSource(item.repo,item.preview)
    return
  }
  if(id.startsWith('version-')){startDownload(versions[Number(id.slice(8))]);return}
  if(id.startsWith('yes-')){
    const action=id.slice(4)
    if(action==='restore'){
      confirmAction('replace',t('This replaces files on the head unit. A new snapshot will be saved first.','Dateien auf der Headunit werden ersetzt. Zuerst wird eine neue Sicherung angelegt.'),t('Restore now','Jetzt wiederherstellen'),true)
      return
    }
    if(action==='replace'){wait(t('Restoring snapshot…','Sicherung wird wiederhergestellt…'));send('restore',restoreId);return}
    if(action==='guided'){
      confirmAction('guidedStart',t('This replaces the build currently running. Keep power connected through both restarts.','Die laufende Version wird ersetzt. Stromversorgung während beider Neustarts aufrechterhalten.'),t('Start guided install','Geführte Installation starten'),true)
      return
    }
    if(action==='guidedStart'){install({target:guidedTarget,guided:true,fromMore});return}
    if(action==='uninstall'){
      confirmAction('remove',t('Both slots, settings and logs will be deleted permanently.','Beide Slots, Einstellungen und Protokolle werden endgültig gelöscht.'),t('Delete permanently','Endgültig löschen'),true)
      return
    }
    wait()
    send(action==='remove'?'uninstall':action,action==='switch'?other(unit.selected):'')
    return
  }
  switch(id) {
    case 'snapshots':case 'history':wait();send(id);break
    case 'recover':askRestore(expected.restoreId);break
    case 'guidedMore':
      fromMore=true
      if(zip)showReview()
      else {go('home');toast(t('Download or choose a ZIP, then select Replace the running build.','ZIP laden oder auswählen, dann „Laufende Version ersetzen“ wählen.'))}
      break
    case 'guided':askGuided();break
    case 'resume':install({target:expected.guide,resume:true});break
    case 'home':case 'more':case 'settings':fromMore=false;go(id);schedule();break
    case 'refresh':case 'connect':connect(unit?'refresh':'connect');break
    case 'network':wait();connect('network');break
    case 'pick':case 'sums':
      wait(t('Checking release…','Release prüfen…'))
      send('pick',id==='pick'?'zip':'sums');break
    case 'appCheck':send(id,$('#appRepo').value);break
    case 'appInstall':send(id,appUpdate.version);break
    case 'appPermission':case 'appCancel':send(id);break
    case 'picker':customSource=false;go('settings');$('#sources').scrollIntoView();break
    case 'custom':customSource=true;render();$('#repo').focus();break
    case 'source':checkSource($('#repo')?.value??config.repo,$('#preview').checked);break
    case 'versions':
      dialog(otherVersions(),`<div id="listing" class="stack">${t('Checking…','Prüfe…')}</div>`,'')
      send('versions');break
    case 'download':startDownload(available);break
    case 'review':showReview();break
    case 'install':install();break
    case 'retry':reviewOnConnect=true;go('home');connect();break
    case 'cancel':send('cancel');break
    case 'confirmed':restart=false;expected=null;send(id);go('home');schedule();break
    case 'restart':case 'logs':wait();send(id);break
    case 'address':case 'password':send(id,$('#'+id).value);wait();break
    case 'switch':confirmAction(id,t('Next start uses ','Nächster Start mit ')+slot(other(unit.selected))+'?');break
    case 'uninstall':confirmAction(id,t('Stop Android Auto and remove AACP?','Android Auto stoppen und AACP entfernen?'),labels().uninstall,true);break
    case 'forget':confirmAction(id,t('The next connection will trust the first host to answer. Verify your network first.','Die nächste Verbindung vertraut dem ersten Host. Prüfe zuerst dein Netzwerk.'),labels().forget,true);break
    case 'disable':confirmAction(id,t('USB updates will stop working.','USB-Updates sind dann nicht mehr möglich.'));break
    case 'repair':confirmAction(id,t('Replace the USB key? Restart and approve USB debugging again.','USB-Schlüssel ersetzen? Neu starten und USB-Debugging erneut erlauben.'));break
    case 'copy':send('copy',e.target.closest('details').querySelector('pre').textContent);toast(t('Copied','Kopiert'));break
    case 'help':
      dialog(t('Connect your head unit','Headunit verbinden'),`<p>${t('Park first. Enable USB debugging, connect by cable, start Android Auto and approve the head unit. USB needs the link helper installed on the car.','Zuerst parken. USB-Debugging aktivieren, Kabel anschließen, Android Auto starten und Headunit zulassen. USB erfordert den Helfer im Fahrzeug.')}</p><p>${t('Or connect by Wi-Fi or Ethernet and check the address in Settings.','Alternativ per WLAN oder Ethernet verbinden und Adresse in den Einstellungen prüfen.')}</p>${issue?details(issue.detail):''}`,button('settings',labels().settings));break
  }
})
let startY
document.addEventListener('touchstart',e=>{startY=scrollY===0?e.touches[0].clientY:null},{passive:true})
document.addEventListener('touchend',e=>{
  if(page==='home'&&!busy&&startY!==null&&e.changedTouches[0].clientY-startY>85)connect(unit?'refresh':'connect')
},{passive:true})
document.addEventListener('visibilitychange',()=>{if(!document.hidden&&page==='home'&&!busy)connect(unit?'refresh':'connect')})
prefs();go('home');send('ready')
