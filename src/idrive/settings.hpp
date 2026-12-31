// settings.hpp - the settings of the menu (NbtAndroidAuto.xml): which file each control writes. One list for both that show the
// menu, the plugin in iDrive (aa_entry_plugin.cpp) and the Settings page of the web server (src/remote/menu.hpp), so a control
// added to the XML and here is in both. Host-tested with the web server (src/remote/test_remote_host.cpp).
// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Valentin Radu
#ifndef NBT_SETTINGS_HPP
#define NBT_SETTINGS_HPP

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#include "m_car.h"

namespace settings {

static const char* g_top="";   // before every path; only the tests set it
static inline int openRam(const char* path) { char p[200];snprintf(p,sizeof(p),"%s%s",g_top,path);return open(p,O_RDONLY); }
static inline void ramFile(const char* path,bool there) {
    char p[200];snprintf(p,sizeof(p),"%s%s",g_top,path);
    if(!there){unlink(p);return;}
    const int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0644);if(fd>=0)close(fd);
}
const char* const kPkgDir="/var/opt/hmi/data/rw/NbtAndroidAutoRT/";
const char* const kSlotMain="libNbtAndroidAutoMain.so";
const char* const kSlotMark="unproven";
// Written by the SRM guard (aa_guard.c) with the slot it chose and started the hook for ("slot=a"); there while the
// plugin runs through it.
const char* const kSlotSrm="/fs/ram3/nbt-aa-srm";
static inline bool slotHas(char slot,const char* name) {
    char p[160];snprintf(p,sizeof(p),"%s%sslot-%c/%s",g_top,kPkgDir,slot,name);
    return access(p,F_OK)==0;
}
// the slot file: the one the loader starts ("a" / "b", a when missing or unreadable, as aa_loader.c reads it)
static inline char slotSelected() {
    char p[160];snprintf(p,sizeof(p),"%s%sslot",g_top,kPkgDir);
    char b[16]={0};
    const int fd=open(p,O_RDONLY);
    if(fd<0)return 'a';
    const int n=read(fd,b,sizeof(b)-1);close(fd);
    for(int i=0;i<n;++i){if(b[i]=='b'||b[i]=='B')return 'b';if(b[i]=='a'||b[i]=='A')return 'a';}
    return 'a';
}
// "Reboot and use slot A / B": the slot file (replaced in one step) and that slot's mark cleared (another try)
static inline void slotChoose(char slot) {
    char p[160],t[168];
    snprintf(p,sizeof(p),"%s%sslot",g_top,kPkgDir);snprintf(t,sizeof(t),"%s.tmp",p);
    const int fd=open(t,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd>=0){
        const char b[2]={slot,'\n'};
        const bool ok=write(fd,b,2)==2;
        close(fd);
        if(ok)rename(t,p); else unlink(t);
    }
    snprintf(p,sizeof(p),"%s%sslot-%c/%s",g_top,kPkgDir,slot,kSlotMark);
    unlink(p);
}
// the slot's version file (the installer: the package version, e.g. "2026.12.07.17-b345a1ff+CLEAN"), its first line
static inline void slotVersion(char slot,char* out,size_t size) {
    out[0]=0;
    char p[160];snprintf(p,sizeof(p),"%s%sslot-%c/version",g_top,kPkgDir,slot);
    const int fd=open(p,O_RDONLY);
    if(fd<0)return;
    const int n=read(fd,out,size-1);close(fd);
    out[n>0?n:0]=0;
    for(char* c=out;*c;++c)if(*c=='\n'||*c=='\r'){*c=0;break;}
}
enum Flag { kFlagSplit, kFlagBackOff, kFlagPanelAuto, kFlagLarge, kFlagSw, kFlag30, kFlagFps,
            kFlagDebug, kFlagRestoreSource, kFlagAltOverlay, kFlagRounded, kFlagBtOn, kFlagTelCp, kFlagFavFirst,
            kFlagNavPhone, kFlagResumeOff, kFlagVoiceOff, kFlagMediaPhone, kFlagSessionLogs,
            kFlagResumeBack, kFlagPromptsMute, kFlagNavOff, kFlagSpeed, kFlag500mA, kFlagMini, kFlagCarGps,
            kFlagWebServer, kFlagPushHome, kFlagPanelPage2, kFlagTouchpad, kFlagSshServer, kFlagMenuHome, kFlags };
const char* const kFlagFile[kFlags]={"split800","hold-back-off","panel-at-start","decoder.panelsize","decoder.sw",
                                     "decoder.30fps","decoder.showfps","decoder.debuginteraction",
                                     "restore-source-off","decoder.altoverlay","carplay.rounded","maintain-bt-on",
                                     "tel-to-carplay","favourites-first","nav-to-phone","resume-off",
                                     "voice-off","media-to-phone","session-logs","resume-back",
                                     "prompts-mute","cluster-nav-off","decoder.speedlimit","carplay.500ma",
                                     "mini-screen","car-gps-on","web-server","push-long-home",
                                     "decoder.panelpage2","touchpad","ssh-server","menu-home"};
// the files "Reset values" removes besides kFlagFile: settings of older versions that nothing reads any more. Since
// 2026-12-21 (owner: devices are chosen one by one, the cluster's options are automatic) also gate-on ("Connect
// automatically"), wifi.off, wifi-onboard.on, bmw-to-fav8 (now bmw-app), hud-lanes, hud.on, hud-modern-3d,
// hud-top-mode, nav-street-name and decoder.screennav; since 2026-12-22 wifi-aa (the wireless program is chosen by
// the phone that comes); since 2026-12-23 resume-back-off (now resume-back, off by default);
// since 2026-12-26 speedlock-exempt (speedLockHook does it without being asked); since 2026-12-28 decoder.novolume and
// decoder.volpill (one volume popup, no choice).
const char* const kOldFlags[]={"anamorph","center800","classic","decoder.hw","start-at-boot.off","nav-off","maintain-bt-off",
                               "call-to-carplay","carplay.480","audio-resample","wifi-onboard.off",
                               "gate-on","wifi.off","wifi-onboard.on","bmw-to-fav8","hud-lanes","hud.on","hud-modern-3d",
                               "hud-top-mode","nav-street-name","decoder.screennav","wifi-aa","resume-back-off","speedlock-exempt",
                               "decoder.novolume","decoder.volpill"};
static inline void pkgPath(const char* name,char* out,size_t size) { snprintf(out,size,"%s%s%s",g_top,kPkgDir,name); }
// a flag is its file; two of them say it in the file: decoder.panelsize "full" (the large overlay), decoder.speedlimit
// "both" (the sign in the cluster and the HUD; any content counts as on, as its readers take it)
static inline bool flagSet(Flag f) {
    char path[128];pkgPath(kFlagFile[f],path,sizeof(path));
    if(f!=kFlagLarge)return access(path,F_OK)==0;
    char b[16]={0};const int fd=open(path,O_RDONLY);
    if(fd<0)return false;
    const int n=read(fd,b,sizeof(b)-1);close(fd);
    return n>=4&&!strncmp(b,"full",4);
}
static inline void flagWrite(Flag f,bool on) {
    char path[128];pkgPath(kFlagFile[f],path,sizeof(path));
    if(!on){unlink(path);return;}
    const int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0)return;
    if(f==kFlagLarge&&write(fd,"full\n",5)!=5){}
    if(f==kFlagSpeed&&write(fd,"both\n",5)!=5){}
    close(fd);
    if(f==kFlagSplit){char a[128];pkgPath("anamorph",a,sizeof(a));unlink(a);}
}
// a checkbox: its action, raBoolModel, flag, and whether ticked means the flag is there (else: absent). "Mute audio
// when announcing navigation" is on two pages (Sound, Navigation): two components, one action and one model.
struct Box { unsigned action,model; Flag flag; bool tickedWhenSet; };
const Box kBoxes[]={{712,793,kFlagBackOff,false},{721,796,kFlagSw,true},{722,797,kFlag30,true},{723,798,kFlagFps,true},
                    {725,789,kFlagDebug,true},{733,786,kFlagRestoreSource,false},
                    {736,788,kFlagRounded,true},
                    {739,782,kFlagFavFirst,true},
                    {903,904,kFlagResumeOff,false},{906,907,kFlagVoiceOff,false},{909,910,kFlagTouchpad,true},
                    {1092,1093,kFlagSessionLogs,true},{1108,1109,kFlagResumeBack,true},
                    {1115,1116,kFlagPromptsMute,true},{1131,1132,kFlagNavOff,false},
                    {2601,2602,kFlag500mA,true},{3001,3002,kFlagCarGps,true},
                    {3301,3302,kFlagWebServer,true},{3304,3305,kFlagSshServer,true},{4404,4405,kFlagSpeed,true},
                    {4407,4408,kFlagAltOverlay,true}};
const int kBoxCount=sizeof(kBoxes)/sizeof(kBoxes[0]);
// "Forward buttons" (page 50): a list, each row a tick of its own (its flag there: ticked), its name and what it does
struct Forward { Flag flag; const char* title; const char* about; };
const Forward kForwards[]={{kFlagMediaPhone,"MEDIA button","Opens current music app"},
                           {kFlagTelCp,"TEL button","Opens the phone's dialer app"},
                           {kFlagNavPhone,"NAV button","Opens current navigation app"},
                           {kFlagMenuHome,"MENU button","Opens home screen in CarPlay / Android Auto"},
                           {kFlagPushHome,"Controller long press","Opens home screen in CarPlay / Android Auto"}};
const int kForwardCount=sizeof(kForwards)/sizeof(kForwards[0]);
const unsigned kForwardList=4170, kForwardListModel=4171, kForwardListAction=4172;
// rows greyed out while another flag is there (set) or not (!set): "Phone button shows Favourites first" while the
// telephone is always kept (the CarPlay-only call mode only), "Show speed limit" while the directions are off, Dead
// reckoning without the car's GPS
struct Greyed { unsigned checkbox; Flag flag; bool set; };
const Greyed kGreyed[]={{845,kFlagBtOn,true},{4403,kFlagNavOff,true},{3100,kFlagCarGps,false},{4410,kFlagPromptsMute,true}};
const int kGreyedCount=sizeof(kGreyed)/sizeof(kGreyed[0]);
// rows that are there only in a car of BMW M's (m_car.h): "M View" (page 93)
const unsigned kMCarRows[]={4230};
const int kMCarRowCount=sizeof(kMCarRows)/sizeof(kMCarRows[0]);
static inline bool mCar() { return m_car(g_top)!=0; }
// The rows with a value (owner 2026-12-21): a row shows its name and, in a box at the right, what is chosen ("Layout
// [Full screen]"); its push opens a page with a list of the options, each a row of two lines (its name, and under it
// what it does) with a check mark at the chosen one, as iDrive's Settings >
// Time/date > Time zone. A pick writes the package file (none for the default); the page stays until the driver's
// BACK (owner 2026-12-23; stays: no longer read). Ids from base (NbtAndroidAuto.xml): the row's list base, its raListModel base + 1, its raAction
// base + 2, the action event that opens the page base + 3 (its combined action's raAction base + 5); the page's list
// base + 7, its raListModel base + 8, its raAction base + 9 (its value: the row). name and shown: the row's two
// texts (the box has room for about 15 letters: emulator 2026-12-22, see rules_patch.hpp); titles and about: an option's two lines (a line of about has room for
// about 58 letters). All English, as free text.
struct Choice { const char* file; const char* name; int n, def; unsigned base, page; bool stays;
                const char* const* values; const char* const* shown; const char* const* titles; const char* const* about; };
const char* const kOpenValues[]={"never","startup","always"};      // nbt_knob (openMode)
const char* const kOpenShown[]={"Never","Only at startup","Always"};
const char* const kOpenAbout[]={"Session is never brought to front after starting",
                                "Bring session to front only at iDrive startup",
                                "Brings session to front as it starts at all times"};
const char* const kGainValues[]={"-24","-21","-18","-15","-12","-9","-6","-3","0","3","6","9","12","15","18","21","24"}; // dB
const char* const kSideValues[]={"auto","left","right"};           // native_service (drive_side)
const char* const kSideShown[]={"Automatic","Left-hand","Right-hand"};
const char* const kSideTitles[]={"Automatic","Left-hand drive","Right-hand drive"};
const char* const kSideAbout[]={"Adjusts image based on steering wheel positioning","Driver sits on the left",
                                "Driver sits on the right"};
const char* const kSchemeValues[]={"auto","day","night"};          // patch 57: night mode
const char* const kSchemeShown[]={"Automatic","Always Light","Always Dark"};
const char* const kSchemeAbout[]={"Suggests dark mode when the headlights are on","Suggests light mode at all times",
                                  "Suggests dark mode at all times"};
const char* const kAudioSourceValues[]={"f3","f6"};                // native_service (audio_source_f6)
const char* const kAudioSourceShown[]={"Automatic","Legacy"};
const char* const kAudioSourceAbout[]={"Override Online Entertainment (F3)","Override Rear-seat Entertainment (F6)"};
const char* const kLayoutValues[]={"full","split","mini"};         // native_service, nbt_carplay, nbt_decoder
const char* const kLayoutShown[]={"Full screen","Split screen","MINI"};
const char* const kLayoutAbout[]={"1280x480, session's image covers entire display",
                                  "800x480, iDrive split screen fits on the right",
                                  "Session's image leaves the rounded edges free"};
const char* const kBtValues[]={"auto","always"};                   // boot.sh (maintain-bt-on)
const char* const kBtShown[]={"Automatic","Always"};
const char* const kBtAbout[]={"Maintains connection only for Android Auto","Maintains connection for CarPlay and Android Auto"};
const char* const kOverlayValues[]={"trip","vehicle","all","none"}; // nbt_decoder's box, as nbt_knob's overlaySet()
const char* const kOverlayShown[]={"Trip","Vehicle","All","None"};
const char* const kOverlayTitles[]={"Trip computer","Vehicle information","All of the above","None"};
const char* const kOverlayAbout[]={"Shows start time, duration, distance, average consumption and average speed",
                                   "Shows range, fuel level, consumption, temperatures and battery voltage",
                                   "Shows all data above in a larger box","Do not overlay any information over the stream"};
const char* const kBmwValues[]={"back","menu","fav8","none"};      // nbt_knob: the car's icon in CarPlay / Android Auto
const char* const kBmwShown[]={"Send BACK","Send MENU","Shortcut 8","Do nothing"};
const char* const kBmwTitles[]={"Send BACK","Send MENU","Trigger shortcut 8","Do nothing"};
const char* const kBmwAbout[]={"Go back to the previous screen in iDrive","Opens iDrive's main menu",
                               "Press button 8 on the user programmable row",
                               "The session will remain on screen"};
// "M View" (page 93): nbt_cluster reads each every 2 s, no restart. How near a turn the directions may cover the cluster's
// Engine / EDC / Steering readout, in metres: at a higher speed (cluster-near-fast), and without "Same" at any speed
// (cluster-near-only). Where the higher one starts is cluster-near-speed, in km/h, by the car's own speed (near_turn.hpp).
// The files are metric; the choices are round numbers in the driver's unit (choiceNow), as many in one as in the other
const char* const kNearValues[]={"same","always","3000","2500","2000","1500","1000","500","300","0"};
const char* const kNearShown[]={"Same","Always","3 km","2.5 km","2 km","1.5 km","1 km","500 m","300 m","Never"};
const char* const kNearMiValues[]={"same","always","3219","2414","1931","1609","1127","805","322","0"};
const char* const kNearMiShown[]={"Same","Always","2 mi","1.5 mi","1.2 mi","1 mi","0.7 mi","0.5 mi","0.2 mi","Never"};
const char* const kNearLine="The readout stays until this near a turn";
const char* const kNearAbout[]={"The distance chosen in Show directions counts","Directions cover the readout on the whole route",kNearLine,kNearLine,kNearLine,kNearLine,kNearLine,
                                kNearLine,kNearLine,"The readout stays, directions on the HUD only"};
const char* const kCutValues[]={"50","60","80","90","100","110","120","130"};
const char* const kCutShown[]={"50 km/h","60 km/h","80 km/h","90 km/h","100 km/h","110 km/h","120 km/h","130 km/h"};
const char* const kCutMiValues[]={"48","64","80","89","97","105","113","121"};
const char* const kCutMiShown[]={"30 mph","40 mph","50 mph","55 mph","60 mph","65 mph","70 mph","75 mph"};
const char* const kCutLine="The distance for higher speed counts from here on";
const char* const kCutAbout[]={kCutLine,kCutLine,kCutLine,kCutLine,kCutLine,kCutLine,kCutLine,kCutLine};
// the unit of those two (cluster-near-units; the menu's only)
const char* const kUnitsValues[]={"auto","mi","km"};
const char* const kUnitsShown[]={"Automatic","Miles","Kilometres"};
const char* const kUnitsAbout[]={"As set in iDrive, kilometres if the car does not say","Distances in miles, speeds in mph","Distances in kilometres, speeds in km/h"};
// the readout first after the guidance moved from the HUD to the cluster (cluster-m-delay, seconds)
const char* const kDelayValues[]={"0","3","5","8","10"};
const char* const kDelayShown[]={"Off","3 seconds","5 seconds","8 seconds","10 seconds"};
const char* const kDelayLine="For overtaking: directions wait this long";
const char* const kDelayAbout[]={"Directions cover the readout at once",kDelayLine,kDelayLine,kDelayLine,kDelayLine};
const Choice kChoices[]={{"open-on-connect","Bring session to front",3,1,4000,46,false,kOpenValues,kOpenShown,kOpenShown,kOpenAbout},
                         {"drive-side","Driver side",3,0,4020,48,false,kSideValues,kSideShown,kSideTitles,kSideAbout},
                         {"color-scheme","Suggested Appearance",3,0,4040,49,false,kSchemeValues,kSchemeShown,kSchemeShown,kSchemeAbout},
                         {"audio-source","Playback method",2,0,4060,57,false,kAudioSourceValues,kAudioSourceShown,kAudioSourceShown,kAudioSourceAbout},
                         {"mini-screen","Layout",3,0,4100,69,false,kLayoutValues,kLayoutShown,kLayoutShown,kLayoutAbout},
                         {"maintain-bt-on","Keep phone connected",2,0,4120,72,false,kBtValues,kBtShown,kBtShown,kBtAbout},
                         {"panel-at-start","Overlay",4,3,4140,74,false,kOverlayValues,kOverlayShown,kOverlayTitles,kOverlayAbout},
                         {"bmw-app","BMW app should",4,0,4160,76,false,kBmwValues,kBmwShown,kBmwTitles,kBmwAbout},
                         {"cluster-near-only","Show directions",9,0,4180,79,false,kNearValues+1,kNearShown+1,kNearShown+1,kNearAbout+1},
                         {"cluster-near-fast","At higher speed",10,0,4200,90,false,kNearValues,kNearShown,kNearShown,kNearAbout},
                         {"cluster-near-speed","Higher speed from",8,4,4210,91,false,kCutValues,kCutShown,kCutShown,kCutAbout},
                         {"cluster-m-delay","Delay after switch",5,0,4220,92,false,kDelayValues,kDelayShown,kDelayShown,kDelayAbout},
                         {"cluster-near-units","Units",3,0,4240,95,false,kUnitsValues,kUnitsShown,kUnitsShown,kUnitsAbout}};
const int kChoiceCount=sizeof(kChoices)/sizeof(kChoices[0]);
// "Overlay" opens page 74, whose first row (a name and its value, as the rows above) opens the options' page 78;
// ids as a row's from its base
const unsigned kOverlayRow=4150, kOverlayPage=78;
const char* const kOverlayRowName="Overlay the following info:";
static inline unsigned choiceList(const Choice& c) { return c.base+7; }
static inline unsigned choiceListModel(const Choice& c) { return c.base+8; }
static inline unsigned choiceListAction(const Choice& c) { return c.base+9; }
// These are not one file with the value (choiceGet / choiceSet keep each consistent):
//   "Playback method" (kAudioSourceChoice): the main audio source the phone's sound plays as, F3 (iDrive's Online
//     Entertainment 1, input_multich_0, the default: Automatic) or F6 (Online Entertainment 2, input_stereo_1, as
//     until 2026-12-06: Legacy), for a car without sound on F3. native_service reads audio-source once at its start
//     (so: after a reboot). With F6 this plugin still takes over Multimedia's Online Entertainment row.
//   "Layout" (kLayoutChoice): Full screen (no file), Split screen (split800: the 800x480 picture at the left, iDrive's
//     own on the right) or MINI (mini-screen: 1200x480 in the middle), as boot.sh, nbt_carplay, native_service and
//     nbt_decoder read them; MINI wins when both are there. From the next connection (native_service's
//     layout_session).
//   "Keep telephone connected over Bluetooth" (kBtChoice): Always is maintain-bt-on, Automatic none (the CarPlay-only
//     call mode; an Android Auto session keeps the telephone anyway); boot.sh at the next boot.
//   "Overlay" (kOverlayChoice): nbt_decoder's trip / vehicle box, with the files nbt_knob's overlaySet() keeps for the
//     cluster's overlay menu: None = no panel-at-start; All = decoder.panelsize "full"; Vehicle = decoder.panelpage2
//     (the small box on its second page); Trip = neither. The session that runs follows at once
//     (/fs/ram3/nbt-aa-panel-off, nbt-aa-panel-page2).
const int kAudioSourceChoice=3, kLayoutChoice=4, kBtChoice=5, kOverlayChoice=6, kNearChoice=8, kFastChoice=9, kCutChoice=10, kUnitsChoice=12;   // indexes in kChoices
// "Audio gain" (Sound, user 2026-12-08): a gauge (component 930).
// Its raGaugeModel 933 holds the level in dB (-24 .. +24, increment 3, as the XML says); its changeAction 1111 fires
// on every rotary step so the plugin writes kGainLive in RAM (polled every 50 ms by cp_audio / aa_media_out) and
// updates text model 932 ("Audio gain: +3 dB", texts 175 .. 191) in real time; raAction 931 commits audio-gain on
// flash (none for 0 dB) and removes kGainLive. As a Choice for choiceGet / choiceSet, without actions or option models.
const Choice kGain={"audio-gain","Audio gain",17,8,0,0,false,kGainValues,0,0,0};
const unsigned kGainAction=931, kGainChangeAction=1111, kGainModel=933, kGainTextModel=932, kGainText=175;
const int kGainMin=-24, kGainStep=3;
const char* const kGainLive="/fs/ram3/nbt-aa-gain";
// "Music volume during navigation" (Navigation): a gauge (component 4410) as Audio gain's: the music's level while a
// prompt is mixed over it, in percent (nav-volume in the package, none for 25; read once a second by cp_audio /
// aa_media_out). Text model 4414 ("Music in navigation: 25%", texts 320 .. 340). No live file: only the text follows the
// turning. Greyed out while "Mute audio when announcing navigation" is ticked (no mixing then).
const char* const kDuckValues[]={"0","5","10","15","20","25","30","35","40","45","50","55","60","65","70","75","80","85","90","95","100"};
const Choice kDuck={"nav-volume","Music volume during navigation",21,5,0,0,false,kDuckValues,0,0,0};
const unsigned kDuckGauge=4410, kDuckAction=4411, kDuckChangeAction=4412, kDuckModel=4413, kDuckTextModel=4414, kDuckText=320;
const int kDuckMin=0, kDuckStep=5;
// "Android Auto DPI" (Developer Options, user 2026-12-08; named so it is clear what it does): a gauge (component 1104) as
// Audio gain's, for Android Auto's DPI (the size of the phone's interface). Android Auto only (user 2026-12-08):
// CarPlay takes no DPI, only the screen's physical size, and ChairPlay found on iOS 18.6 that 100 or 400 mm wide draw
// the same picture. raGaugeModel 1107: 100 .. 200 DPI, increment 10; raAction 1105; text model 1106 ("Android Auto DPI: 150", texts 164 .. 174). The package file
// interface-dpi, none for the DPI boot.sh starts native_service with (/fs/ram3/nbt-aa-dpi-boot: 150, 140 in the classic
// picture mode, or mode.dpi / vid.dpi by hand), which is the gauge's default (kDpiBoot); native_service gives it to every
// Android Auto session (NBT_VID_DPI). The phone takes a DPI only when it connects, so a change during an Android Auto
// session asks native_service to connect it again (kReconnectFile, user 2026-12-08: right away): ByeBye, a USB reset of
// the phone, a new session with the new DPI (a few seconds without picture and sound).
const char* const kDpiValues[]={"100","110","120","130","140","150","160","170","180","190","200"};
const Choice kDpi={"interface-dpi","Android Auto DPI",11,5,0,0,false,kDpiValues,0,0,0};   // def: dpiChoice()
const unsigned kDpiAction=1105, kDpiModel=1107, kDpiTextModel=1106, kDpiText=164;
const int kDpiMin=100, kDpiStep=10;
const char* const kDpiBoot="/fs/ram3/nbt-aa-dpi-boot";
const char* const kReconnectFile="/fs/ram3/nbt-aa-reconnect";   // native_service: end the session, connect again
// a gauge's value to its step: clamped to the gauge, then the nearest step
static inline int gaugeStep(int v,int min,int step,int n) {
    const int max=min+(n-1)*step;
    if(v<min)v=min;
    if(v>max)v=max;
    return (v-min+step/2)/step;
}
// kDpi with its default: boot.sh's DPI (its nearest step), 150 when unknown (the service not started yet)
static inline Choice dpiChoice() {
    Choice c=kDpi;
    char b[16]={0};const int fd=openRam(kDpiBoot);
    if(fd>=0){
        const int n=read(fd,b,sizeof(b)-1);close(fd);
        const int dpi=n>0?atoi(b):0;
        if(dpi>0)c.def=gaugeStep(dpi,kDpiMin,kDpiStep,c.n);
    }
    return c;
}
// a number written by hand: the nearest of c's values from first to last
static inline int nearestValue(const Choice& c,int v,int first,int last) {
    int best=first;
    for(int i=first+1;i<=last;++i)if(abs(atoi(c.values[i])-v)<abs(atoi(c.values[best])-v))best=i;
    return best;
}
static inline int choiceGet(const Choice& c) {
    char path[128];pkgPath(c.file,path,sizeof(path));
    if(c.base==kChoices[kLayoutChoice].base)return flagSet(kFlagMini)?2:flagSet(kFlagSplit)?1:0;
    if(c.base==kChoices[kBtChoice].base)return flagSet(kFlagBtOn)?1:0;
    if(c.base==kChoices[kOverlayChoice].base)return !flagSet(kFlagPanelAuto)?3:flagSet(kFlagLarge)?2:flagSet(kFlagPanelPage2)?1:0;
    char b[16]={0};const int fd=open(path,O_RDONLY);
    if(fd<0)return c.def;
    if(read(fd,b,sizeof(b)-1)<0)b[0]=0;
    close(fd);
    if(c.base==kChoices[kNearChoice].base){   // no number in it: 300, as nbt_cluster has it
        const int m=*b>='0'&&*b<='9'?atoi(b):300;
        return m==0?c.n-1:nearestValue(c,m,1,c.n-2);
    }
    if(c.base==kChoices[kFastChoice].base&&*b>='0'&&*b<='9')return atoi(b)==0?c.n-1:nearestValue(c,atoi(b),2,c.n-2);
    if(c.base==kChoices[kCutChoice].base){const int v=atoi(b);return v<20||v>300?c.def:nearestValue(c,v,0,c.n-1);}   // as nbt_cluster takes it
    for(int i=0;i<c.n;++i){const size_t l=strlen(c.values[i]);if(!strncmp(b,c.values[i],l)&&(b[l]=='\n'||b[l]==0||b[l]=='\r'))return i;}
    return c.def;
}
static inline void choiceSet(const Choice& c,int i) {
    char path[128];pkgPath(c.file,path,sizeof(path));
    if(c.base==kChoices[kLayoutChoice].base){   // (flagWrite drops the old anamorph file with split800)
        flagWrite(kFlagSplit,i==1);
        flagWrite(kFlagMini,i==2);
        return;
    }
    if(c.base==kChoices[kBtChoice].base){flagWrite(kFlagBtOn,i==1);return;}
    if(c.base==kChoices[kOverlayChoice].base){
        if(i==3){ramFile("/fs/ram3/nbt-aa-panel-off",true);flagWrite(kFlagPanelAuto,false);return;}
        if(i==2)flagWrite(kFlagLarge,true);
        else{
            flagWrite(kFlagLarge,false);
            ramFile("/fs/ram3/nbt-aa-panel-page2",i==1);
            flagWrite(kFlagPanelPage2,i==1);
        }
        flagWrite(kFlagPanelAuto,true);
        ramFile("/fs/ram3/nbt-aa-panel-off",false);
        return;
    }
    // the higher speed: no file is 60 mph (97 km/h) in nbt_cluster, so 100 km/h is written
    if(i==c.def&&(c.base!=kChoices[kCutChoice].base||!strcmp(c.values[i],"97"))){unlink(path);return;}
    const int fd=open(path,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0)return;
    char b[16];const int n=snprintf(b,sizeof(b),"%s\n",c.values[i]);
    if(write(fd,b,(size_t)n)!=n){}
    close(fd);
}
// miles in the M View page: as chosen in "Units", else as iDrive has it (the plugin's file from CDS vehicle.units)
const char* const kMilesFile="/fs/ram3/nbt-aa-miles";
static inline bool milesNow() {
    const int u=choiceGet(kChoices[kUnitsChoice]);
    if(u)return u==1;
    const int fd=openRam(kMilesFile);
    if(fd>=0)close(fd);
    return fd>=0;
}
// kChoices[i] as the menu has it now: the M View distances and speeds in the driver's unit. choiceGet and choiceSet take it too
static inline Choice choiceNow(int i) {
    Choice c=kChoices[i];
    if((i==kNearChoice||i==kFastChoice||i==kCutChoice)&&milesNow()){
        const int from=i==kNearChoice?1:0;
        c.values=i==kCutChoice?kCutMiValues:kNearMiValues+from;
        c.shown=c.titles=i==kCutChoice?kCutMiShown:kNearMiShown+from;
    }
    return c;
}
static inline void writeGainLive(int i) {
    char live[160],tmp[168];snprintf(live,sizeof(live),"%s%s",g_top,kGainLive);snprintf(tmp,sizeof(tmp),"%s.tmp",live);
    const int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC,0644);
    if(fd<0)return;
    char b[16];const int n=snprintf(b,sizeof(b),"%s\n",kGain.values[i]);
    if(write(fd,b,(size_t)n)!=n){}
    close(fd);
    rename(tmp,live);
}
const unsigned kAboutSlotModel[2]={1041,1043}, kAboutButton=1044, kAboutButtonModel=1046, kSlotAskModel=1051;
const unsigned kLogModel[4]={1098,1099,1100,1101};   // Logging's grey lines
const long long kLogLimit=20LL*1024*1024;   // native_service's log_limit: 10 MB each for logs and logs.prev
// the session logs and the bytes of one logs folder (missing: nothing)
static inline void logCount(const char* dir,int* sessions,long long* bytes) {
    DIR* d=opendir(dir);
    if(!d)return;
    struct dirent* e;
    while((e=readdir(d))!=0){
        char path[400];snprintf(path,sizeof(path),"%s/%s",dir,e->d_name);
        struct stat st;
        if(stat(path,&st)!=0||!S_ISREG(st.st_mode))continue;
        *bytes+=st.st_size;
        const char* n=e->d_name;   // carplay-<session>.log, capture-<session>.log (not the -last copies)
        const char* rest=!strncmp(n,"carplay-",8)?n+8:!strncmp(n,"capture-",8)?n+8:0;
        if(rest&&*rest>='0'&&*rest<='9')++*sessions;
    }
    closedir(d);
}
const char* const kLogActive="/fs/ram3/nbt-aa-logging";
const unsigned kListenAction=703, kListenModel=791, kResetYes=731, kResetNo=732, kRebootNo=734;
// the device lists of Connections (devices.hpp): their components, raListModels and raActions (a push carries the row);
// "Manage USB devices": its OK; "Manage Bluetooth devices": the button's action and the focus events that open
// iDrive's own Bluetooth page, used in turn (iDrive refuses a focus event from its 11th use on)
const unsigned kUsbList=4420, kUsbListModel=4421, kUsbListAction=4422;
const unsigned kForgetList=4425, kForgetListModel=4426, kForgetListAction=4427, kForgetOk=4429;
const unsigned kBtList=4430, kBtListModel=4431, kBtListAction=4432;
// the line under a device list that has no rows, and its text model (the web page shows it by that)
const unsigned kUsbEmpty=5010, kForgetEmpty=5011, kBtEmpty=5012, kUsbEmptyModel=6072, kForgetEmptyModel=6073, kBtEmptyModel=6074;
const char* const kNoEntries="(no entries)";
const unsigned kManageBtAction=4434, kManageBtEvent=4440, kManageBtEvents=10;
// --- what a control does, for both
static inline bool boxTicked(int i) { return flagSet(kBoxes[i].flag)==kBoxes[i].tickedWhenSet; }
static inline void boxSet(int i,bool ticked) { flagWrite(kBoxes[i].flag,ticked==kBoxes[i].tickedWhenSet); }
static inline bool forwardTicked(int i) { return flagSet(kForwards[i].flag); }
static inline bool forwardPush(int row) { if(row<0||row>=kForwardCount)return false;flagWrite(kForwards[row].flag,!forwardTicked(row));return true; }
static inline bool greyed(unsigned checkbox) {   // when any of its rows says so
    for(int j=0;j<kGreyedCount;++j)if(kGreyed[j].checkbox==checkbox&&flagSet(kGreyed[j].flag)==kGreyed[j].set)return true;
    return false;
}
// "Reset values"; true: Android Auto's DPI is another one now (the web server's flag is the caller's matter, before and after)
static inline bool resetAll() {
    char path[128];
    for(int i=0;i<kFlags;++i){pkgPath(kFlagFile[i],path,sizeof(path));unlink(path);}
    for(size_t i=0;i<sizeof(kOldFlags)/sizeof(kOldFlags[0]);++i){pkgPath(kOldFlags[i],path,sizeof(path));unlink(path);}
    for(int c=0;c<kChoiceCount;++c){pkgPath(kChoices[c].file,path,sizeof(path));unlink(path);}
    pkgPath(kGain.file,path,sizeof(path));unlink(path);
    ramFile(kGainLive,false);
    pkgPath(kDuck.file,path,sizeof(path));unlink(path);
    const Choice dpi=dpiChoice();
    const int before=choiceGet(dpi);
    pkgPath(kDpi.file,path,sizeof(path));unlink(path);
    return before!=dpi.def;
}
// About's line of slot 'a' / 'b'; running: the slot in use or 0. "(in use, srm)": loaded through the SRM part
// (user 2026-12-22)
static inline void slotLine(char s,char running,char* line,size_t size) {
    char v[64];slotVersion(s,v,sizeof(v));
    bool srm=false;
    if(s==running){const int fd=openRam(kSlotSrm);if(fd>=0){srm=true;close(fd);}}
    if(!slotHas(s,kSlotMain))snprintf(line,size,"Slot %c: empty",s-'a'+'A');
    else snprintf(line,size,"Slot %c: %s%s",s-'a'+'A',v[0]?v:"no version file",s==running?srm?" (in use, srm)":" (in use)":slotHas(s,kSlotMark)?" (broken)":"");
}
static inline char slotOther(char running) { return running=='a'?'b':running=='b'?'a':slotSelected(); }   // About's button offers it
// Logging's grey lines; false: they are hidden
static inline bool loggingLines(char line[4][96]) {
    char dir[128];snprintf(dir,sizeof(dir),"%s%s",g_top,kLogActive);
    const bool on=flagSet(kFlagSessionLogs), active=access(dir,F_OK)==0;
    int sessions=0; long long bytes=0;
    pkgPath("logs",dir,sizeof(dir));
    logCount(dir,&sessions,&bytes);
    pkgPath("logs.prev",dir,sizeof(dir));
    logCount(dir,&sessions,&bytes);
    snprintf(line[0],96,"%s",on&&active?"Logging since the last start":on?"Logging starts after a reboot":"Logging stops after a reboot");
    snprintf(line[1],96,"Sessions logged: %d",sessions);
    snprintf(line[2],96,"Space used: %.1f MB of %lld MB",bytes/1048576.0,kLogLimit/1048576);
    struct statvfs fs;
    pkgPath("",dir,sizeof(dir));
    if(statvfs(dir,&fs)==0){
        const double unit=fs.f_frsize?(double)fs.f_frsize:(double)fs.f_bsize;
        snprintf(line[3],96,"Storage: %.0f MB free of %.0f MB",fs.f_bavail*unit/1048576.0,fs.f_blocks*unit/1048576.0);
    } else snprintf(line[3],96,"Storage: size not known");
    return on||active;
}

}   // namespace settings
#endif
