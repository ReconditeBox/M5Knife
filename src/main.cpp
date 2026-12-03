#include <Arduino.h>
#define DISABLE_CODE_FOR_RECEIVER
#define SEND_PWM_BY_TIMER
#define IR_TX_PIN 44
#include <IRremote.hpp>
#include <M5Cardputer.h>
#include <SPI.h>
#include <SD.h>
#include <USB.h>
#include <USBMSC.h>
#include <tusb.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <Preferences.h>
#include <lwip/sockets.h>
#include <lwip/inet.h>
#include <lwip/netdb.h>
#include <unistd.h>
#include <esp_system.h>
#include <BLEDevice.h>
#include <BLEScan.h>
#include <cstring>
#include <ctype.h>
#include <vector>
#include <algorithm>
#include <new>
#include <time.h>
#include "sd_fat32_formatter.h"
#include "connection_history_page.h"

// Embedded by PlatformIO into flash; these symbols are generated from src/splash.jpg.
extern const uint8_t splashJpgStart[] asm("_binary_src_splash_jpg_start");
extern const uint8_t splashJpgEnd[] asm("_binary_src_splash_jpg_end");
extern const uint8_t iconJpgStart[] asm("_binary_src_icons_bin_start");
extern const uint8_t iconJpgEnd[] asm("_binary_src_icons_bin_end");
// Nine individually encoded 64x53 JPEGs packed consecutively in icons.bin,
// ordered to match the launcher. Offsets include the final end marker.
static constexpr uint32_t ICON_OFFSETS[10]={
  0,1548,3099,4741,6440,7996,9561,11228,12640,14188
};

// M5Stack Cardputer Adv microSD slot, shared with the original Cardputer.
static constexpr int SD_CS = 12, SD_MOSI = 14, SD_MISO = 39, SD_SCK = 40;
static constexpr uint16_t BG = 0x0841, FG = 0xDFBE, ACCENT = 0x07E0;
static constexpr uint16_t MUTED = 0x8410, SEL = 0x020E, WARN = 0xFD20;
// Consistent red menu focus; retain the original green for status/success.
static constexpr uint16_t MENU_RED = 0xF800, MENU_RED_DARK = 0xA800;
static constexpr uint16_t MENU_SELECT_BG = 0x3002, MENU_EDGE = 0x4208;
static constexpr const char* M5KNIFE_VERSION="0.8.23-dev";
static constexpr const char* M5KNIFE_BUILD=__DATE__ " " __TIME__;

using Keys = Keyboard_Class::KeysState;
enum class Screen { Home, Files, Viewer, Disk, FormatWarn, FormatConfirm, Usb, ConnectionLogger, Input, Confirm, Message, Wifi, Network, NetInfo, NetInput, NetResult, WifiAnalyzer, WifiAp, WifiChannels, WifiSignal, Bluetooth, BluetoothMenu, BluetoothKeyboard, BleDetails, BleConnecting, BleServices, BleChars, BleChar, Infrared, IrManual, IrEdit, IrRemote, IrLibrary, Status, WifiPassword, WifiConnecting, About, AboutQr, Settings, Editor, EditorSearch, EditorExit, HttpFiles, HttpPortEdit };
enum class Action { None, Mkdir, Rename, Delete, NewText };
struct Entry { String name; bool dir; uint64_t size; };

static Screen screen = Screen::Home, returnScreen = Screen::Files;
// In-place redraws preserve the static header/footer to avoid screen flashes.
static bool uiRefreshInPlace=false;
static String uiLastFooter;
static Action action = Action::None;
static std::vector<Entry> entries;
static String fileScanError;
static String cwd = "/", inputText, message, selectedPath;
static bool sdReady = false;
// SD must never be handed to USB MSC or formatted while logging.
static bool connLoggerGuardActive=false;
static size_t selected = 0, scrollPos = 0;
static int homeIndex = 0, diskIndex = 0;
static String sdFormatText;
static int statusScroll=0;
static int aboutScroll=0;
static int settingsIndex=0, viewerTop=0, editorLine=0, editorColumn=0;
static uint16_t httpPort=80; // Persistent HTTP listener port, default matches old versions.
static String httpPortInput;
static bool autoWifi=true, ntpEnabled=true, keyBeepEnabled=false;
static int brightness=128, sleepMinutes=0, tzHours=0;
static uint32_t lastInteraction=0;
static String editorText, searchText, editorNotice;
static bool editorDirty=false, editorSearchMode=false;
static bool ntpStarted=false;
static bool waitingKeyRelease = false;
static uint32_t keyBeepNoticeAt=0;
// Sample the battery without touching SD, USB or radio task state.
// The popup is non-modal: MSC safe-eject and keyboard/network servicing continue.
static int batteryReportedPercent=-1;  // -1 means no reliable reading yet
static bool batteryAlertLatched=false;
static uint32_t batteryNextSample=0;
static uint32_t batteryAlertUntil=0;
static constexpr int BATTERY_LOW_THRESHOLD=5;
static constexpr int BATTERY_REARM_THRESHOLD=9;
static constexpr uint32_t BATTERY_SAMPLE_MS=5000;
static constexpr uint32_t BATTERY_POPUP_MS=8000;
static bool batteryIsLow(){
  return batteryReportedPercent>=0 && batteryReportedPercent<=BATTERY_LOW_THRESHOLD;
}
static bool batteryPopupActive(){
  return batteryAlertUntil!=0 && (int32_t)(batteryAlertUntil-millis())>0;
}

struct ScanEntry { String label; int rssi; bool secured; };
static std::vector<ScanEntry> scanEntries;
static size_t scanSelection = 0, scanScroll = 0;
static String scanStatus;
static bool bleInitialized = false;
static void bleExplorerResetScan();
static void bleExplorerCapture(BLEAdvertisedDevice&);
static int netMenuIndex=0;
// A new server instance is constructed for each HTTP session so its listen
// port can change without rebooting or modifying PlatformIO settings.
static WebServer* httpFiles=nullptr;
static bool httpRunning=false,httpUploadFailed=false;
static bool httpHotspotActive=false;
static uint8_t httpQrMode=0; // 0 status, 1 WiFi join QR, 2 HTTP URL QR
static String hotspotSsid="M5Knife", hotspotPassword="M5Knife1234";
static String httpAccessCode,httpLastAccessCode,httpUploadPath;
// Browser-only PIN login. Never use the six digits as a reusable bearer token:
// each authenticated browser instead receives an unpredictable, HTTP-only cookie.
struct HttpSession { String token; uint32_t lastUsed=0; };
static HttpSession httpSessions[4];
static constexpr uint32_t HTTP_SESSION_IDLE_MS=12UL*60UL*60UL*1000UL;
static constexpr const char* HTTP_COOKIE_NAME="M5K_SESSION";
static bool httpMdnsActive=false;
static String httpMdnsHostname; // Actual MAC-derived name advertised for this HTTP session
static File httpUploadFile;
static File httpFindOpenFolder;
static uint32_t httpRequests=0;
// Incremental search runs one directory per browser request, keeping G0 alive.
static std::vector<String> httpFindDirs;
static size_t httpFindNext=0,httpFindEntries=0,httpFindMatches=0;
static uint32_t httpFindToken=0;
static bool httpFindTruncated=false;
static String httpFindLower;
static constexpr size_t HTTP_FIND_MAX_DIRS=256;
static constexpr size_t HTTP_FIND_MAX_ENTRIES=20000;
static constexpr size_t HTTP_FIND_MAX_RESULTS=200;
static bool netPingMode=false;
static int netTool=0;
static size_t netResultScroll=0;
static String netTarget, netOutput;
static String netDefaultTarget="8.8.8.8";
static void startHttpFiles(bool forceHotspot=false);
static void drawNetworkMenu();
static void drawNetworkInfo();
static void drawNetworkInput();
static void drawNetworkResult();
static void runNetworkQuery();
static void goHome();

static int irMenuIndex=0, irEditField=0;
static uint16_t irAddress=0;
static uint8_t irCommand=0;
static String irEditText, irNotice;
static String irName="No IR profile";
static uint16_t irProfileAddress=0;
static bool irProfileLoaded=false;
static bool irProfileSamsung=false;
static int irRemoteSelection=0;
static int irLibrarySelection=0;
static int irLibraryScroll=0;
static constexpr int IR_LIBRARY_SLOTS=8;
static const char* const irButtonNames[]={"POWER","VOLUP","VOLDOWN","CHUP","CHDOWN","MUTE"};
static uint8_t irButtonCommands[6]={};
static bool irButtonPresent[6]={};
struct IrSavedProfile {
  int slot=0;
  String name;
  uint16_t address=0;
  bool samsung=false;
  uint8_t commands[6]={};
  bool present[6]={};
};
static std::vector<IrSavedProfile> irProfiles;
static int irActiveSlot=0;
static bool parseHexValue(String value,uint32_t& out,uint32_t limit) {
  value.trim();
  if(value.startsWith("0x") || value.startsWith("0X")) value.remove(0,2);
  if(!value.length() || value.length()>8) return false;
  uint32_t v=0;
  for(char c:value) {
    int n=(c>='0'&&c<='9')?c-'0':(c>='a'&&c<='f')?c-'a'+10:(c>='A'&&c<='F')?c-'A'+10:-1;
    if(n<0) return false;
    v=(v<<4)|n;
  }
  if(v>limit) return false;
  out=v; return true;
}
static void irSend(uint16_t address,uint8_t command,bool samsung=false) {
  if(samsung) {
    // Profile uses conventional MSB-first Samsung32 hex codes such as
    // POWER E0E040BF => ADDRESS=E0E0, POWER=40.
    uint32_t raw=((uint32_t)address<<16)|((uint32_t)command<<8)|(uint8_t)~command;
    IrSender.sendSamsungMSB(raw,32);
  } else {
    IrSender.sendNEC(address,command,0);
  }
  irNotice=String("Sent ")+(samsung?"Samsung":"NEC")+" 0x"+String(address,HEX)+"/0x"+String(command,HEX);
}

static String wifiTarget, wifiPassword;
static uint32_t wifiConnectStarted = 0;
static constexpr uint32_t WIFI_CONNECT_TIMEOUT_MS = 18000;
// Bounded auto-connect attempts: an absent saved AP must never monopolise the
// radio and prevent a Wi-Fi scan. Other saved networks are tried in turn.
static constexpr uint32_t WIFI_AUTO_ATTEMPT_MS = 12000;
static constexpr uint32_t WIFI_AUTO_RETRY_MS = 60000;
static bool wifiAutoAttemptActive = false;
static size_t wifiAutoRecordIndex = 0;
static uint32_t wifiAutoAttemptStarted = 0;
static uint32_t wifiAutoNextAt = 0;
static void draw();
static void irLoadLibrary();
static void beginWifiConnection(); // Used by SD WiFi config loader.
static void showMessage(const String&, Screen);

// Give manual scanning and manual connections priority over background retries.
// A failed STA connection attempt (including library auto-reconnect) can
// prevent the ESP32 driver from completing a scan. Do not drop a real link.
static void wifiPauseAutomaticConnection() {
  wifiAutoAttemptActive=false;
  wifiAutoRecordIndex=0;
  wifiAutoNextAt=millis()+WIFI_AUTO_RETRY_MS;
  if(WiFi.status()==WL_CONNECTED){
    // An auto-connect may have succeeded just before the user opened Scan.
    // Preserve normal reconnect behaviour for this already working link.
    WiFi.setAutoReconnect(true);
  }else{
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false,false); // Keep Wi-Fi STA enabled and NVS intact.
    delay(120);                  // Give the driver time to cancel its scan/connect.
  }
}

static void scanWifi() {
  // Opening Wi-Fi Scan must work even if the boot-time saved SSID is absent.
  wifiPauseAutomaticConnection();
  scanEntries.clear(); scanSelection=scanScroll=0;
  screen=Screen::Wifi;
  scanStatus="Scanning WiFi...";
  draw();
  WiFi.mode(WIFI_STA);
  WiFi.scanDelete();
  int count=WiFi.scanNetworks(false,true);
  // A connection attempt may have just been cancelled; retry a failed scan
  // once after resetting the disconnected station. Never drop a live link.
  if(count<0 && WiFi.status()!=WL_CONNECTED){
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false,false);
    delay(200);
    WiFi.scanDelete();
    count=WiFi.scanNetworks(false,true);
  }
  if (count<0) scanStatus="Scan failed - press R retry";
  else {
    for (int i=0;i<count && i<64;++i) {
      String name=WiFi.SSID(i);
      if (!name.length()) name="<hidden>";
      scanEntries.push_back({name, WiFi.RSSI(i), WiFi.encryptionType(i)!=WIFI_AUTH_OPEN});
    }
    scanStatus=String(count)+" network(s)";
  }
  WiFi.scanDelete();
  draw();
}
static void scanBluetooth() {
  bleExplorerResetScan();
  scanEntries.clear(); scanSelection=scanScroll=0;
  screen=Screen::Bluetooth;
  scanStatus="Scanning BLE...";
  draw();
  if (!bleInitialized) { BLEDevice::init("M5Knife Keyboard"); bleInitialized=true; }
  BLEScan* scanner=BLEDevice::getScan();
  scanner->setActiveScan(true);
  BLEScanResults results=scanner->start(4,false);
  const int total=results.getCount();
  for(int i=0;i<total && i<64;++i) {
    BLEAdvertisedDevice d=results.getDevice(i);
    String name=d.haveName()?String(d.getName().c_str()):String(d.getAddress().toString().c_str());
    if (!name.length()) name="Unknown BLE";
    scanEntries.push_back({name,d.getRSSI(),false});
    bleExplorerCapture(d); // snapshot metadata before BLEScanResults is freed
  }
  scanStatus=String(total)+" BLE device(s)";
  scanner->clearResults();
  draw();
}

static USBMSC msc;
static bool usbActive = false;
static bool usbConfigured = false;
static bool usbStarted = false;
static bool usbPhysicallyAttached = false;
// The USB pull-up being enabled does NOT mean a PC has enumerated this device.
static bool usbLastHostMounted = false;
static volatile bool usbSuspended = false;
static uint32_t usbSectorCount = 0;
static uint8_t probeSector[512];
// Callback counters are inspected only on the USB screen.
// Use critical sections because USB callbacks run in another task.
static portMUX_TYPE mscStatsMux = portMUX_INITIALIZER_UNLOCKED;
static uint32_t mscReads=0, mscWrites=0, mscErrors=0;
static uint32_t mscSlowReads=0, mscSlowWrites=0, mscMaxReadMs=0, mscMaxWriteMs=0;
// USB callbacks execute on another task. Never unmount the SD while one runs.
static uint32_t mscInFlight=0,mscLastFinishedMs=0;
static bool usbStopNotice=false;
static void beginMSC(){
  portENTER_CRITICAL(&mscStatsMux);
  ++mscInFlight;
  portEXIT_CRITICAL(&mscStatsMux);
}
static void recordMSC(bool write, uint32_t elapsed, bool success) {
  portENTER_CRITICAL(&mscStatsMux);
  if (write) {
    ++mscWrites;
    if (elapsed > mscMaxWriteMs) mscMaxWriteMs=elapsed;
    if (elapsed >= 100) ++mscSlowWrites;
  } else {
    ++mscReads;
    if (elapsed > mscMaxReadMs) mscMaxReadMs=elapsed;
    if (elapsed >= 100) ++mscSlowReads;
  }
  if (!success) ++mscErrors;
  if(mscInFlight>0)--mscInFlight;
  mscLastFinishedMs=millis();
  portEXIT_CRITICAL(&mscStatsMux);
}

static volatile bool usbEjected = false, usbWriting = false;
static uint32_t sdCheckAt = 0;
static constexpr uint32_t SD_CHECK_INTERVAL = 2500;
// MSC callbacks run in the USB task, never access the FAT filesystem while active.
static int32_t mscRead(uint32_t lba, uint32_t offset, void* buffer, uint32_t size) {
  beginMSC();
  const uint32_t startMs=millis();
  const uint32_t count=usbSectorCount;
  bool ok=usbActive && count && offset<512 &&
    (uint64_t)lba*512+offset+size <= (uint64_t)count*512;
  if (ok) {
    uint8_t sector[512], *out=(uint8_t*)buffer;
    uint32_t pos=0;
    while (pos<size) {
      uint32_t n=lba+(offset+pos)/512, off=(offset+pos)%512;
      uint32_t bytes=std::min(512U-off,size-pos);
      if (!SD.readRAW(sector,n)) {ok=false;break;}
      memcpy(out+pos,sector+off,bytes);
      pos+=bytes;
    }
  }
  recordMSC(false,millis()-startMs,ok);
  return ok ? (int32_t)size : -1;
}
static int32_t mscWrite(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t size) {
  beginMSC();
  const uint32_t startMs=millis();
  const uint32_t count=usbSectorCount;
  bool ok=usbActive && count && offset<512 &&
    (uint64_t)lba*512+offset+size <= (uint64_t)count*512;
  if (ok) {
    usbWriting=true;
    uint8_t sector[512];uint32_t pos=0;
    while(pos<size) {
      uint32_t n=lba+(offset+pos)/512,off=(offset+pos)%512;
      uint32_t bytes=std::min(512U-off,size-pos);
      if ((off || bytes!=512) && !SD.readRAW(sector,n)) {ok=false;break;}
      memcpy(sector+off,buffer+pos,bytes);
      if (!SD.writeRAW(sector,n)) {ok=false;break;}
      pos+=bytes;
    }
    usbWriting=false;
  }
  recordMSC(true,millis()-startMs,ok);
  return ok ? (int32_t)size : -1;
}
static bool mscStartStop(uint8_t, bool start, bool eject) {
  if (eject && !start) usbEjected = true;
  if (start) usbEjected = false;
  return true;
}
static void usbEvent(void*, esp_event_base_t base, int32_t event, void*) {
  if (base != ARDUINO_USB_EVENTS) return;
  if (event == ARDUINO_USB_SUSPEND_EVENT) usbSuspended = true;
  if (event == ARDUINO_USB_RESUME_EVENT) usbSuspended = false;
}


static void drawStartupSplash(){
  auto& d=M5Cardputer.Display;
  d.fillScreen(0x0000);
  const uint32_t imageBytes=(uint32_t)((uintptr_t)splashJpgEnd-(uintptr_t)splashJpgStart);
  d.drawJpg(splashJpgStart,imageBytes,0,0);
}
// Fit text to the small 240px display without splitting a UTF-8 code point.
// Font0 mostly uses 6px glyphs. The per-line budgets keep clear of the
// scrollbar and screen edge; truncated names retain their useful beginning.
static String uiShortText(const String& text,size_t maxBytes){
  if(text.length()<=maxBytes)return text;
  if(maxBytes<=3)return text.substring(0,maxBytes);
  size_t end=maxBytes-3;
  while(end>0 && (((uint8_t)text[end])&0xC0)==0x80)--end;
  return text.substring(0,end)+"...";
}
static void header(const char* text) {
  if(uiRefreshInPlace)return; // Preserve static chrome during list navigation.
  auto& d=M5Cardputer.Display;
  d.fillScreen(BG);
  d.fillRect(0,0,240,19,0x0205);
  d.setTextSize(1);
  d.setTextColor(screen==Screen::Home?MENU_RED:ACCENT,0x0205);
  d.drawString("M5KNIFE",5,5);
  d.setTextColor(MUTED,0x0205);
  d.drawString("v0.8.18",56,5);
  // Title is right-aligned, never overlapping the brand or SD/WiFi icons.
  d.setTextColor(FG,0x0205);
  d.drawRightString(uiShortText(String(text),15),188,5);
  const int sx=196,sy=3;
  const uint16_t sdInk=sdReady?MUTED:0x4208;
  d.drawLine(sx+3,sy,sx+11,sy,sdInk);
  d.drawLine(sx+11,sy,sx+11,sy+12,sdInk);
  d.drawLine(sx+11,sy+12,sx,sy+12,sdInk);
  d.drawLine(sx,sy+12,sx,sy+3,sdInk);
  d.drawLine(sx,sy+3,sx+3,sy,sdInk);
  if(sdReady)d.fillRect(sx+3,sy+5,6,4,ACCENT);
  else d.drawRect(sx+3,sy+5,6,4,0x4208);
  // Grey outline means not connected; green means linked.
  const uint16_t wifiInk=WiFi.status()==WL_CONNECTED?ACCENT:0x4208;
  const int wx=224,wy=12;
  d.drawArc(wx,wy,9,8,220,320,wifiInk);
  d.drawArc(wx,wy,6,5,220,320,wifiInk);
  d.fillCircle(wx,wy,2,wifiInk);
  d.drawFastHLine(0,18,188,0x2804);
  d.drawFastHLine(0,18,screen==Screen::Home?94:32,MENU_RED_DARK);
}
static void footer(const String& text) {
  if(uiRefreshInPlace)return;
  uiLastFooter=text;
  auto& d=M5Cardputer.Display;
  d.fillRect(0,120,240,15,0x0205);
  d.drawFastHLine(0,120,240,screen==Screen::Home?0x3802:0x2104);
  d.setTextSize(1);
  d.setTextColor(MUTED,0x0205);
  if(batteryIsLow()){
    // Keep a persistent warning even after the eight-second popup fades.
    d.drawString(uiShortText(text,27),4,123);
    d.setTextColor(WARN,0x0205);
    d.drawRightString(String("LOW ")+String(batteryReportedPercent)+"%",236,123);
  }else d.drawString(uiShortText(text,38),4,123);
}
static void drawBatteryAlertOverlay(){
  if(!batteryPopupActive())return;
  auto& d=M5Cardputer.Display;
  const uint16_t panel=0x2002;
  d.fillRoundRect(15,40,210,65,8,panel);
  d.drawRoundRect(15,40,210,65,8,WARN);
  d.setTextColor(WARN,panel);
  d.setTextSize(1);
  d.drawCenterString("LOW BATTERY",120,47);
  d.setTextSize(2);
  d.drawCenterString(String(batteryReportedPercent)+"%",120,61);
  d.setTextSize(1);
  d.setTextColor(FG,panel);
  d.drawCenterString("Connect USB power",120,91);
}

static void line(int y,const String& s,bool active=false,uint16_t color=FG) {
  auto& d=M5Cardputer.Display;
  // Always clear the previous contents of a navigation row, including
  // characters left over when a row changes from a long to a short label.
  if(uiRefreshInPlace)d.fillRect(3,y-2,234,screen==Screen::Viewer?14:13,BG);
  const bool menuFocus=active && screen!=Screen::Viewer;
  if(active)d.fillRoundRect(3,y-2,234,13,3,menuFocus?MENU_SELECT_BG:SEL);
  if(menuFocus)d.fillRect(4,y,3,9,MENU_RED);
  d.setTextSize(1);
  d.setTextColor(active?(menuFocus?0xFFFF:ACCENT):color,
                 active?(menuFocus?MENU_SELECT_BG:SEL):BG);
  d.drawString(uiShortText(s,menuFocus?37:38),menuFocus?11:7,y);
}
// Thin right-edge scrollbar; visible only when a list has hidden rows.
static void scrollIndicator(int total,int visible,int first,int top=21,int height=95){
  auto& d=M5Cardputer.Display;
  constexpr int x=238;
  // Clear an old thumb when lists scroll or shrink without a full redraw.
  if(uiRefreshInPlace)d.fillRect(x,top,2,height,BG);
  if(total<=visible)return;
  d.drawFastVLine(x,top,height,0x2308);
  d.drawFastVLine(x+1,top,height,0x2308);
  const int thumb=std::max(9,height*visible/total);
  const int range=total-visible;
  const int offset=range>0?(constrain(first,0,range)*(height-thumb))/range:0;
  d.fillRect(x,top+offset,2,thumb,MENU_RED_DARK);
}
static int resultLineCount(const String& text){
  if(text.isEmpty())return 0;
  int count=0;
  for(size_t i=0;i<text.length();++i)if(text[i]=='\n')++count;
  if(!text.endsWith("\n"))++count;
  return count;
}
static String basenameOf(const String& p) {
  int k = p.lastIndexOf('/'); return p.substring(k + 1);
}
static String childPath(const String& name) {
  return cwd == "/" ? "/" + name : cwd + "/" + name;
}
static bool mountSd() {
  // Release the HTTP search's open directory handle before resetting FAT.
  // Search state belongs to one HTTP session; abort it if media is reset.
  if(httpFindOpenFolder)httpFindOpenFolder.close();
  httpFindDirs.clear();httpFindLower="";httpFindNext=0;
  ++httpFindToken;
  // SD.begin() alone is not sufficient to declare the card usable.
  sdReady = false;
  SD.end();
  SPI.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  if (!SD.begin(SD_CS, SPI, 16000000)) return false;
  if (SD.cardType() == CARD_NONE || SD.cardSize() == 0) {
    SD.end();
    return false;
  }
  File root = SD.open("/");
  const bool usable = root && root.isDirectory();
  if (root) root.close();
  if (!usable) {
    SD.end();
    return false;
  }
  sdReady = true;
  return true;
}
static bool probeSd() {
  if (!sdReady) return mountSd();
  if (SD.cardType()==CARD_NONE || !SD.cardSize() || !SD.readRAW(probeSector, 0)) {
    // HTTP may have a directory open for incremental filename search.
    // Never call SD.end() with that live handle.  loop() will then stop
    // the HTTP service and report the missing card to the user.
    if(httpFindOpenFolder)httpFindOpenFolder.close();
    httpFindDirs.clear();httpFindLower="";httpFindNext=0;
    ++httpFindToken;
    sdReady=false;
    SD.end();
    return false;
  }
  return true;
}
// Unified SD configuration. Old files are kept as migration backups.
static const char* CONFIG_FILE="/M5KNIFE.CFG";
static bool configWriteAtomic(const String& data);
static bool configReadFile(const char* path,String& out);
static String activeConfig;
static String configError;
static bool nvsReady=false;
static bool httpCredentialsReady=false;
static String httpLockReason="Access code unavailable";
static uint8_t httpFailedLogins=0;
static uint32_t httpFailureWindowAt=0,httpLockedUntil=0;
static bool httpCodeValid(const String& code){
  if(code.length()!=6)return false;
  for(char c:code)if(c<'0'||c>'9')return false;
  return true;
}
// Validate all incoming config before replacing the last working NVS copy.
// Unknown section keys are retained for compatibility with older firmware.
static bool configNumber(const String& value,int lowest,int highest){
  if(value.isEmpty()||value.length()>6)return false;
  size_t begin=value[0]=='-'?1:0;
  if(begin==value.length())return false;
  for(size_t i=begin;i<value.length();++i)
    if(value[i]<'0'||value[i]>'9')return false;
  const long number=value.toInt();
  return number>=lowest && number<=highest;
}
static bool configValidate(const String& data){
  configError="Invalid configuration";
  if(data.isEmpty()||data.length()>16384){configError="Config exceeds 16 KiB";return false;}
  for(unsigned char c:data)
    if(c==0 || (c<32 && c!='\r' && c!='\n' && c!='\t')){
      configError="Config contains control bytes";return false;
    }
  std::vector<String> sections;
  String section;
  bool settings=false,httpd=false;
  size_t from=0;
  while(from<data.length()){
    int end=data.indexOf('\n',from);
    if(end<0)end=data.length();
    String row=data.substring(from,end);
    from=end+1;
    if(row.endsWith("\r"))row.remove(row.length()-1);
    if(row.isEmpty()||row.startsWith("#")||row.startsWith(";"))continue;
    if(row.startsWith("[")){
      if(!row.endsWith("]")||row.length()<3||row.length()>32){
        configError="Invalid section header";return false;
      }
      String name=row.substring(1,row.length()-1);
      for(char c:name)if(!((c>='A'&&c<='Z')||
                             (c>='0'&&c<='9')||c=='_')){
        configError="Invalid section name";return false;
      }
      for(const auto& prior:sections)if(prior==name){
        configError="Duplicate section: "+name;return false;
      }
      sections.push_back(name);section=name;
      if(name=="SETTINGS")settings=true;
      if(name=="HTTPD")httpd=true;
      continue;
    }
    if(section.isEmpty()){configError="Config data outside section";return false;}
    const int eq=row.indexOf('=');
    if(eq<=0)continue; // Preserve existing comments / extension fields.
    String key=row.substring(0,eq),value=row.substring(eq+1);
    if(section=="SETTINGS"){
      if((key=="AUTO_WIFI"||key=="NTP"||key=="KEY_BEEP") &&
         !configNumber(value,0,1)){configError="Invalid setting: "+key;return false;}
      if(key=="BRIGHTNESS"&&!configNumber(value,20,255)){
        configError="Invalid BRIGHTNESS";return false;
      }
      if(key=="SLEEP_MIN"&&!configNumber(value,0,60)){
        configError="Invalid SLEEP_MIN";return false;
      }
      if(key=="TZ_HOURS"&&!configNumber(value,-12,14)){
        configError="Invalid TZ_HOURS";return false;
      }
    }else if(section=="HTTPD"){
      // Obsolete USERNAME keys from older exports are ignored on import
      // and removed from NVS during credential migration.
      // Existing v0.8.5 passwords remain valid only during one-time migration.
      if(key=="PASSWORD"&&value!="1234"&&
         (value.length()<8||value.length()>64)){
        configError="Invalid legacy HTTP password";return false;
      }
      if(key=="ACCESS_CODE"&&!httpCodeValid(value)){
        configError="HTTP access code needs exactly six digits";return false;
      }
      if(key=="PORT"&&!configNumber(value,1,65535)){
        configError="HTTP port must be 1-65535";return false;
      }
    }else if(section=="HOTSPOT"){
      if(key=="SSID"&&(value.isEmpty()||value.length()>32)){
        configError="Invalid hotspot SSID";return false;
      }
      if(key=="PASSWORD"&&(value.length()<8||value.length()>63)){
        configError="Hotspot password needs 8-63 chars";return false;
      }
    }else if(section=="WIFI"&&(key.startsWith("SSID")||key.startsWith("PASS"))){
      if((key.startsWith("SSID")&&(value.isEmpty()||value.length()>32))||
         (key.startsWith("PASS")&&value.length()>63)){
        configError="Invalid saved WiFi record";return false;
      }
    }
  }
  if(!settings||!httpd){configError="Missing SETTINGS or HTTPD section";return false;}
  configError="";
  return true;
}
static bool configStoreNvs(const String& data){
  if(!nvsReady||data.length()>16384)return false;
  Preferences prefs;
  if(!prefs.begin("m5knife",false))return false;
  size_t done=prefs.putBytes("config",data.c_str(),data.length()+1);
  prefs.end();return done==data.length()+1;
}
static bool configLoadNvs(String& data){
  if(!nvsReady)return false;
  Preferences prefs;
  if(!prefs.begin("m5knife",true))return false;
  size_t count=prefs.getBytesLength("config");
  if(count<2||count>16385){prefs.end();return false;}
  std::vector<char> bytes(count);
  size_t got=prefs.getBytes("config",bytes.data(),count);
  prefs.end();if(got!=count||bytes.back()!=0)return false;
  data=String(bytes.data());return data.length()==count-1;
}
static bool configApply(const String& data){
  if(!configValidate(data))return false;
  if(!configStoreNvs(data)){configError="NVS write failed";return false;}
  activeConfig=data;configError="";
  return true;
}
static bool configExportSd(){
  if(usbActive){configError="USB owns SD";return false;}
  if(!sdReady&&!mountSd()){configError="SD not mounted";return false;}
  if(!configWriteAtomic(activeConfig)){configError="SD write failed";return false;}
  configError="";return true;
}
static bool configImportSd(){
  if(usbActive){configError="USB owns SD";return false;}
  if(!sdReady&&!mountSd()){configError="SD not mounted";return false;}
  String data;
  if(!configReadFile(CONFIG_FILE,data)){configError="Cannot read M5KNIFE.CFG";return false;}
  return configApply(data);
}

static bool configReadFile(const char* path,String& out){
  File f=SD.open(path,FILE_READ);
  if(!f)return false;
  if(f.size()>16384){f.close();return false;}
  out="";out.reserve(f.size()+1);
  while(f.available())out+=(char)f.read();
  f.close();return true;
}
static String configSection(const String& data,const String& section){
  String tag="["+section+"]";
  int pos=data.indexOf(tag);
  while(pos>=0){
    if((pos==0||data[pos-1]=='\n') &&
      (pos+(int)tag.length()==(int)data.length()||data[pos+tag.length()]=='\r'||data[pos+tag.length()]=='\n')){
      int begin=data.indexOf('\n',pos);
      if(begin<0)return "";
      ++begin;
      int next=data.indexOf("\n[",begin);
      return data.substring(begin,next<0?data.length():next+1);
    }
    pos=data.indexOf(tag,pos+1);
  }
  return "";
}
static bool configWriteAtomic(const String& data){
  if(data.length()>16384)return false;
  const char* tmp="/m5knife.tmp";
  const char* backup="/m5knife.bak";
  SD.remove(tmp);
  File f=SD.open(tmp,FILE_WRITE);if(!f)return false;
  size_t written=f.print(data);f.flush();f.close();
  if(written!=data.length()){SD.remove(tmp);return false;}
  SD.remove(backup);
  bool hadOriginal=SD.exists(CONFIG_FILE);
  if(hadOriginal&&!SD.rename(CONFIG_FILE,backup)){SD.remove(tmp);return false;}
  if(!SD.rename(tmp,CONFIG_FILE)){
    if(hadOriginal)SD.rename(backup,CONFIG_FILE);
    SD.remove(tmp);return false;
  }
  SD.remove(backup);
  return true;
}
static String configWithSection(String original,const String& name,const String& body){
  String header="["+name+"]",replacement=header+"\n"+body;
  if(!replacement.endsWith("\n"))replacement+="\n";
  int pos=original.indexOf(header);
  if(pos>=0&&(pos==0||original[pos-1]=='\n')){
    int next=original.indexOf("\n[",pos+header.length());
    if(next>=0)original=original.substring(0,pos)+replacement+original.substring(next+1);
    else original=original.substring(0,pos)+replacement;
  }else{
    if(original.length()&&!original.endsWith("\n"))original+="\n";
    original+=replacement;
  }
  return original;
}
static bool configReplaceSection(const String& name,const String& body){
  return configApply(configWithSection(activeConfig,name,body));
}
// Update a single credential without removing other fields in its section.
static String configWithValue(String original,const String& section,
                              const String& key,const String& value){
  const String body=configSection(original,section);
  const String prefix=key+"=";
  String updated;
  bool found=false;
  int offset=0;
  while(offset<(int)body.length()){
    int end=body.indexOf('\n',offset);
    if(end<0)end=body.length();
    String row=body.substring(offset,end);
    if(row.startsWith(prefix)){
      if(!found)updated+=prefix+value+"\n";
      found=true;
    }else if(!row.isEmpty())updated+=row+"\n";
    offset=end+1;
  }
  if(!found)updated+=prefix+value+"\n";
  return configWithSection(original,section,updated);
}
// Remove the obsolete long HTTP password when migrating to a six-digit code.
// Other configuration keys/sections are preserved.
static String configWithoutValue(String original,const String& section,const String& key){
  String body=configSection(original,section);
  String updated;
  const String prefix=key+"=";
  int offset=0;
  while(offset<(int)body.length()){
    int end=body.indexOf('\n',offset);
    if(end<0)end=body.length();
    String row=body.substring(offset,end);
    if(!row.startsWith(prefix)&&!row.isEmpty())updated+=row+"\n";
    offset=end+1;
  }
  return configWithSection(original,section,updated);
}
// [WIFI] in /M5KNIFE.CFG uses SSID1/PASS1, SSID2/PASS2, etc.
// Preserve spaces and punctuation in values; no trimming or comment parsing.
struct WifiRecord { String ssid, pass; };
static constexpr size_t MAX_WIFI_RECORDS=16;
static bool wifiConfigNvsReady() {
  return nvsReady;
}
static bool readWifiRecords(std::vector<WifiRecord>& records) {
  records.clear();
  String data;
  data=activeConfig;
  String wifiBlock=configSection(data,"WIFI");
  if(wifiBlock.isEmpty())return true;
  size_t offset=0;
  String names[MAX_WIFI_RECORDS], passwords[MAX_WIFI_RECORDS];
  bool hasName[MAX_WIFI_RECORDS]={}, hasPassword[MAX_WIFI_RECORDS]={};
  while(offset<wifiBlock.length()) {
    int eol=wifiBlock.indexOf('\n',offset);
    String v=eol<0?wifiBlock.substring(offset):wifiBlock.substring(offset,eol);
    offset=eol<0?wifiBlock.length():eol+1;
    if(v.endsWith("\r")) v.remove(v.length()-1);
    int eq=v.indexOf('=');
    if(eq<0) continue;
    String key=v.substring(0,eq), value=v.substring(eq+1);
    bool isSsid=key.startsWith("SSID"), isPass=key.startsWith("PASS");
    if(!isSsid && !isPass) continue;
    String number=key.substring(isSsid?4:4);
    if(!number.length()) continue;
    bool digits=true;
    for(size_t j=0;j<number.length();++j)
      if(number[j]<'0'||number[j]>'9') {digits=false;break;}
    if(!digits) continue;
    int slot=number.toInt();
    if(slot<1 || slot>(int)MAX_WIFI_RECORDS) continue;
    if(isSsid) {names[slot-1]=value;hasName[slot-1]=true;}
    else {passwords[slot-1]=value;hasPassword[slot-1]=true;}
  }
  for(size_t i=0;i<MAX_WIFI_RECORDS;++i)
    if(hasName[i]&&hasPassword[i]&&names[i].length()>0&&names[i].length()<=32&&passwords[i].length()<=63)
      records.push_back({names[i],passwords[i]});
  return true;
}
// Use an explicitly saved [WIFI] password for a matching scanned SSID.
// Do not use an empty saved password for a secured network; the user can
// enter a new password instead. Passwords are never printed on the scanner.
static bool savedWifiPasswordFor(const String& ssid, String& password) {
  std::vector<WifiRecord> records;
  if(!readWifiRecords(records))return false;
  for(const auto& item:records){
    if(item.ssid==ssid && !item.pass.isEmpty()){
      password=item.pass;
      return true;
    }
  }
  return false;
}
static bool writeWifiRecords(const std::vector<WifiRecord>& records) {
  String body;
  for(size_t i=0;i<records.size();++i)
    body+=String("SSID")+String(i+1)+"="+records[i].ssid+"\n"+
      "PASS"+String(i+1)+"="+records[i].pass+"\n";
  return configReplaceSection("WIFI",body);
}
static void saveWifiConfig() {
  if(WiFi.status()!=WL_CONNECTED || WiFi.SSID()!=wifiTarget) {
    scanStatus="Connect first, then P";draw();return;
  }
  if(!wifiConfigNvsReady()) {scanStatus="NVS unavailable";draw();return;}
  if(wifiTarget.isEmpty() || wifiTarget.length()>32 ||
     wifiTarget.indexOf('\n')>=0 || wifiTarget.indexOf('\r')>=0 ||
     wifiPassword.indexOf('\n')>=0 || wifiPassword.indexOf('\r')>=0) {
    scanStatus="Invalid credentials";draw();return;
  }
  std::vector<WifiRecord> records;
  if(!readWifiRecords(records)) {
    scanStatus="Cannot read saved WiFi";draw();return;
  }
  bool found=false;
  for(auto& item:records)
    if(item.ssid==wifiTarget) {item.pass=wifiPassword;found=true;break;}
  if(!found) {
    if(records.size()>=MAX_WIFI_RECORDS) {scanStatus="WiFi config full";draw();return;}
    records.push_back({wifiTarget,wifiPassword});
  }
  scanStatus=writeWifiRecords(records) ? "WiFi saved in NVS" : "NVS save failed";
  draw();
}
static void loadWifiConfig() {
  if(!wifiConfigNvsReady()) {scanStatus="NVS unavailable";draw();return;}
  std::vector<WifiRecord> records;
  if(!readWifiRecords(records)) {scanStatus="No saved WiFi in NVS";draw();return;}
  if(records.empty()) {scanStatus="No valid saved networks";draw();return;}
  // L connects to the highlighted network if saved; otherwise report it.
  if(scanSelection>=scanEntries.size()) {scanStatus="Select a network first";draw();return;}
  const String target=scanEntries[scanSelection].label;
  for(const auto& item:records) {
    if(item.ssid==target) {
      wifiTarget=item.ssid;
      wifiPassword=item.pass;
      beginWifiConnection();
      return;
    }
  }
  scanStatus="Selected WiFi not in M5KNIFE.CFG";draw();
}

static void readSettings(){
  // Config imports may omit individual settings. Reset all optional fields
  // before applying the new config so none leak from the previous config.
  autoWifi=true;ntpEnabled=true;keyBeepEnabled=false;
  brightness=128;sleepMinutes=0;tzHours=0;
  httpAccessCode="";httpPort=80;
  String data=activeConfig;
  if(data.isEmpty())return;
  String block=configSection(data,"SETTINGS");
  int offset=0;
  while(offset<(int)block.length()){
    int end=block.indexOf('\n',offset);
    String row=end<0?block.substring(offset):block.substring(offset,end);
    offset=end<0?block.length():end+1;row.trim();
    int equal=row.indexOf('=');if(equal<0)continue;
    String key=row.substring(0,equal),value=row.substring(equal+1);
    if(key=="AUTO_WIFI")autoWifi=value!="0";
    else if(key=="KEY_BEEP")keyBeepEnabled=value=="1";
    else if(key=="NTP")ntpEnabled=value!="0";
    else if(key=="BRIGHTNESS")brightness=constrain(value.toInt(),20,255);
    else if(key=="SLEEP_MIN")sleepMinutes=constrain(value.toInt(),0,60);
    else if(key=="TZ_HOURS")tzHours=constrain(value.toInt(),-12,14);
  }
  block=configSection(data,"HTTPD");offset=0;
  while(offset<(int)block.length()){
    int end=block.indexOf('\n',offset);
    String row=end<0?block.substring(offset):block.substring(offset,end);
    offset=end<0?block.length():end+1;
    if(row.endsWith("\r"))row.remove(row.length()-1);
    int equal=row.indexOf('=');if(equal<0)continue;
    String key=row.substring(0,equal),value=row.substring(equal+1);
    if(key=="ACCESS_CODE"&&httpCodeValid(value))httpLastAccessCode=value;
    if(key=="PORT"&&configNumber(value,1,65535))httpPort=(uint16_t)value.toInt();
  }
  // Optional [HOTSPOT] config in the same NVS-backed M5KNIFE.CFG.
  // Missing or invalid values use the built-in defaults, including on re-import.
  hotspotSsid="M5Knife";
  hotspotPassword="M5Knife1234";
  block=configSection(data,"HOTSPOT");offset=0;
  while(offset<(int)block.length()){
    int end=block.indexOf('\n',offset);
    String row=end<0?block.substring(offset):block.substring(offset,end);
    offset=end<0?block.length():end+1;
    if(row.endsWith("\r"))row.remove(row.length()-1);
    int equal=row.indexOf('=');if(equal<0)continue;
    String key=row.substring(0,equal),value=row.substring(equal+1);
    if(key=="SSID"&&value.length()>=1&&value.length()<=32 &&
       value.indexOf('\r')<0 && value.indexOf('\n')<0)hotspotSsid=value;
    else if(key=="PASSWORD"&&value.length()>=8&&value.length()<=63 &&
       value.indexOf('\r')<0 && value.indexOf('\n')<0)hotspotPassword=value;
  }
}
// The hotspot remains protected by a persistent WPA2 password. HTTP uses a
// fresh six-digit session code; only the PREVIOUS code is stored in NVS so a
// subsequent server launch (even after reboot) cannot repeat it.
static String generatedPassword(size_t count){
  const char alphabet[]="ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
  String out;out.reserve(count);
  for(size_t i=0;i<count;++i)out+=alphabet[esp_random()%(sizeof(alphabet)-1)];
  return out;
}
static String generatedAccessCode(){
  char code[7];
  snprintf(code,sizeof(code),"%06lu",(unsigned long)(esp_random()%1000000UL));
  return String(code);
}
static bool hardenCredentials(){
  httpCredentialsReady=false;
  httpLockReason="Credentials unavailable";
  if(!nvsReady){
    configError="NVS unavailable for credentials";
    httpLockReason=configError;return false;
  }
  const bool rotateHotspot=hotspotPassword=="M5Knife1234" ||
                           hotspotPassword.length()<8;
  const String legacy=configSection(activeConfig,"HTTPD");
  const bool removeLegacy=legacy.indexOf("PASSWORD=")>=0;
  const bool removeOldCode=legacy.indexOf("ACCESS_CODE=")>=0;
  const bool removeUsername=legacy.indexOf("USERNAME=")>=0;
  if(rotateHotspot||removeLegacy||removeOldCode||removeUsername){
    const String newHotspot=rotateHotspot?generatedPassword(16):hotspotPassword;
    String updated=activeConfig;
    if(removeLegacy)updated=configWithoutValue(updated,"HTTPD","PASSWORD");
    if(removeOldCode)updated=configWithoutValue(updated,"HTTPD","ACCESS_CODE");
    if(removeUsername)updated=configWithoutValue(updated,"HTTPD","USERNAME");
    if(rotateHotspot)updated=configWithValue(updated,"HOTSPOT",
                                               "PASSWORD",newHotspot);
    if(!configApply(updated)){httpLockReason=configError;return false;}
    hotspotPassword=newHotspot;
  }
  httpAccessCode=""; // No active session yet.
  if(!configValidate(activeConfig)){
    httpLockReason="Invalid configuration";return false;
  }
  httpCredentialsReady=true;httpLockReason="";
  return true;
}
// A code never survives server shutdown. Save only its numeric value as the
// previous code; fail closed when NVS cannot retain it.
static bool httpNewSessionCode(){
  if(!nvsReady)return false;
  Preferences prefs;
  if(!prefs.begin("m5knife",false))return false;
  const uint32_t last=prefs.getUInt("http_last",1000000U);
  String newCode=generatedAccessCode();
  for(int retry=0;retry<8 &&
      (newCode==httpLastAccessCode || newCode.toInt()==(int)last);++retry)
    newCode=generatedAccessCode();
  if(newCode==httpLastAccessCode || newCode.toInt()==(int)last){
    uint32_t next=(last<1000000U?last:(uint32_t)httpLastAccessCode.toInt());
    do{
      next=(next+1)%1000000U;
      newCode=String(next);
      while(newCode.length()<6)newCode="0"+newCode;
    }while(newCode==httpLastAccessCode || next==last);
  }
  const size_t saved=prefs.putUInt("http_last",(uint32_t)newCode.toInt());
  prefs.end();
  if(saved!=sizeof(uint32_t))return false;
  httpLastAccessCode=newCode;
  httpAccessCode=newCode;
  return true;
}
static bool saveSettings(){
  String body=String("AUTO_WIFI=")+(autoWifi?"1":"0")+"\n"+
    "NTP="+(ntpEnabled?"1":"0")+"\n"+
    "BRIGHTNESS="+String(brightness)+"\n"+
    "SLEEP_MIN="+String(sleepMinutes)+"\n"+
    "TZ_HOURS="+String(tzHours)+"\n"+
    "KEY_BEEP="+String(keyBeepEnabled?"1":"0")+"\n";
  return configReplaceSection("SETTINGS",body);
}
// Persist only the sound option. Do not save unsaved brightness/network
// settings as a side effect of the Fn+S keyboard shortcut.
static bool saveKeyBeep(){
  String block=configSection(activeConfig,"SETTINGS");
  if(activeConfig.indexOf("[SETTINGS]")<0)return false;
  String updated;
  bool replaced=false;
  const String key="KEY_BEEP=";
  int at=0;
  while(at<(int)block.length()){
    int end=block.indexOf('\n',at);
    if(end<0)end=block.length();
    String row=block.substring(at,end);
    if(row.startsWith(key)){
      row=key+String(keyBeepEnabled?"1":"0");
      replaced=true;
    }
    updated+=row+"\n";
    at=end+1;
  }
  if(!replaced)updated+=key+String(keyBeepEnabled?"1":"0")+"\n";
  return configReplaceSection("SETTINGS",updated);
}
static void keyClick(){
  if(!keyBeepEnabled)return;
  // The Cardputer speaker API queues a short tone without a delay().
  // Channel 0 interrupts the previous click when typing quickly.
  const uint32_t pitch=1200+(esp_random()%2000);
  M5Cardputer.Speaker.tone((float)pitch,18,0,true);
}
static void applySettings(){
  M5Cardputer.Display.setBrightness(brightness);
}
static void startNtp(){
  if(ntpEnabled && !ntpStarted && WiFi.status()==WL_CONNECTED){
    configTime(tzHours*3600,0,"pool.ntp.org","time.google.com");
    ntpStarted=true;
  }
}
static void autoConnectWifi(){
  if(!autoWifi||httpHotspotActive||WiFi.status()==WL_CONNECTED)return;
  // Schedule rather than block setup/HTTP teardown. A saved SSID may be out
  // of range; a background attempt must have a finite end and release radio.
  wifiAutoAttemptActive=false;
  wifiAutoRecordIndex=0;
  wifiAutoNextAt=millis();
}
static void wifiAutomaticTick(){
  if(!autoWifi||httpHotspotActive)return;
  // Never race a scan, password entry, manual join, or Wi-Fi analyser.
  if(screen==Screen::Wifi || screen==Screen::WifiPassword ||
     screen==Screen::WifiConnecting || screen==Screen::WifiAnalyzer ||
     screen==Screen::WifiAp || screen==Screen::WifiChannels ||
     screen==Screen::WifiSignal)return;
  const uint32_t now=millis();
  if(WiFi.status()==WL_CONNECTED){
    if(wifiAutoAttemptActive){
      wifiAutoAttemptActive=false;
      WiFi.setAutoReconnect(true); // Maintain an established network normally.
      Serial.println("[WiFi] Saved network connected");
    }
    wifiAutoRecordIndex=0;
    wifiAutoNextAt=now+WIFI_AUTO_RETRY_MS;
    return;
  }
  if(wifiAutoAttemptActive){
    if((uint32_t)(now-wifiAutoAttemptStarted)<WIFI_AUTO_ATTEMPT_MS)return;
    // The SSID could not be reached. Stop this association/reconnect attempt
    // before moving to the next saved network or permitting manual scanning.
    WiFi.setAutoReconnect(false);
    WiFi.disconnect(false,false);
    Serial.println("[WiFi] Saved network timeout; trying next if available");
    wifiAutoAttemptActive=false;
    ++wifiAutoRecordIndex;
    wifiAutoNextAt=millis()+250;
    return;
  }
  if((int32_t)(now-wifiAutoNextAt)<0)return;
  std::vector<WifiRecord> saved;
  if(!readWifiRecords(saved)||saved.empty()){
    wifiAutoNextAt=now+WIFI_AUTO_RETRY_MS;
    return;
  }
  if(wifiAutoRecordIndex>=saved.size()){
    // All saved SSIDs failed. Don't reconnect continuously: leave the radio
    // free, retry the list in a minute, and always permit manual scanning.
    wifiAutoRecordIndex=0;
    wifiAutoNextAt=now+WIFI_AUTO_RETRY_MS;
    return;
  }
  const WifiRecord& candidate=saved[wifiAutoRecordIndex];
  wifiTarget=candidate.ssid;
  wifiPassword=candidate.pass;
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(false); // Do not let the library loop indefinitely.
  WiFi.begin(wifiTarget.c_str(),wifiPassword.c_str());
  wifiAutoAttemptStarted=millis();
  wifiAutoAttemptActive=true;
  Serial.printf("[WiFi] Trying saved network %u/%u: %s\n",
                (unsigned)(wifiAutoRecordIndex+1),(unsigned)saved.size(),
                wifiTarget.c_str());
}
static void drawSettings(){
  header("SETTINGS");
  String rows[]={
    String("Auto WiFi: ")+(autoWifi?"ON":"OFF"),
    String("NTP sync: ")+(ntpEnabled?"ON":"OFF"),
    "Timezone: UTC"+String(tzHours>=0?"+":"")+String(tzHours),
    "Brightness: "+String(brightness),
    "Sleep: "+(sleepMinutes?String(sleepMinutes)+" min":String("Never")),
    "Save settings",
    "Sync time now",
    "Import config from SD",
    "Export config to SD",
    "HTTP port: "+String(httpPort)+" (Enter edit)"
  };
  // Seven lines fit between the 19px header and 15px footer.
  const int first=std::max(0,settingsIndex-6);
  for(int i=first;i<10 && i<first+7;i++)
    line(22+(i-first)*14,rows[i],i==settingsIndex);
  scrollIndicator(10,7,first);
  footer(settingsIndex==9?"Enter edit HTTP port  B/G0 back":
                          "Up/Down select  Left/Right edit");
}
static void drawHttpPortEdit(){
  header("HTTP PORT");
  line(26,"TCP port (1-65535):",false,ACCENT);
  line(48,httpPortInput+"_",false,FG);
  line(76,"Default: 80",false,MUTED);
  footer("Enter save  Del erase  Fn+` cancel");
}
static void settingsActivate(int delta){
  if(settingsIndex==0){
    autoWifi=!autoWifi;
    if(!autoWifi){
      if(wifiAutoAttemptActive)wifiPauseAutomaticConnection();
    }else autoConnectWifi();
  }
  else if(settingsIndex==1){ntpEnabled=!ntpEnabled;ntpStarted=false;}
  else if(settingsIndex==2){tzHours=constrain(tzHours+delta,-12,14);ntpStarted=false;}
  else if(settingsIndex==3)brightness=constrain(brightness+delta*16,20,255);
  else if(settingsIndex==4)sleepMinutes=constrain(sleepMinutes+delta,0,60);
  else if(settingsIndex==5){showMessage(saveSettings()?"Settings saved in NVS":"NVS save failed",Screen::Settings);return;}
  else if(settingsIndex==6){ntpStarted=false;startNtp();}
  else if(settingsIndex==7){
    if(configImportSd()){
      readSettings();irLoadLibrary();applySettings();
      ntpStarted=false;
      if(hardenCredentials())showMessage("Config imported and validated",Screen::Settings);
      else showMessage("Imported; HTTP locked: "+configError,Screen::Settings);
    }else showMessage("Import rejected: "+configError,Screen::Settings);
    return;
  }
  else if(settingsIndex==8){
    if(configExportSd())showMessage("Exported M5KNIFE.CFG",Screen::Settings);
    else showMessage("Export failed: "+configError,Screen::Settings);
    return;
  }
  else if(settingsIndex==9){
    httpPortInput=String(httpPort);
    screen=Screen::HttpPortEdit;draw();return;
  }
  applySettings();
  uiRefreshInPlace=true;
  drawSettings();
  uiRefreshInPlace=false;
}

// Each slot is backed by a complete named section in NVS configuration.
// Slot 1 accepts the original [REMOTE] section for backwards compatibility.
static bool irParseProfile(int slot,IrSavedProfile& profile){
  String block=configSection(activeConfig,slot==1?"REMOTE":String("REMOTE")+String(slot));
  if(slot==1&&block.isEmpty())block=configSection(activeConfig,"REMOTE1");
  if(block.isEmpty())return false;
  uint32_t address=0;
  bool addressOk=false,protocolOk=false;
  IrSavedProfile parsed;
  parsed.slot=slot;
  int offset=0;
  while(offset<(int)block.length()){
    int end=block.indexOf('\n',offset);
    String row=end<0?block.substring(offset):block.substring(offset,end);
    offset=end<0?block.length():end+1;
    row.trim();
    if(row.isEmpty()||row.startsWith("#")||row.startsWith(";"))continue;
    int equal=row.indexOf('=');if(equal<0)continue;
    String key=row.substring(0,equal),value=row.substring(equal+1);
    key.trim();value.trim();
    if(key=="NAME")parsed.name=value.substring(0,32);
    else if(key=="PROTOCOL"){
      if(value.equalsIgnoreCase("NEC")){parsed.samsung=false;protocolOk=true;}
      else if(value.equalsIgnoreCase("SAMSUNG")){parsed.samsung=true;protocolOk=true;}
      else protocolOk=false;
    }else if(key=="ADDRESS")addressOk=parseHexValue(value,address,65535);
    else for(int i=0;i<6;i++)if(key==irButtonNames[i]){
      uint32_t command=0;
      if(parseHexValue(value,command,255)){
        parsed.commands[i]=(uint8_t)command;
        parsed.present[i]=true;
      }
    }
  }
  if(!addressOk||!protocolOk)return false;
  parsed.address=(uint16_t)address;
  if(parsed.name.isEmpty())parsed.name="Remote "+String(slot);
  profile=parsed;return true;
}
static void irApplyProfile(size_t index){
  if(index>=irProfiles.size()){
    irProfileLoaded=false;
    irName="No IR profile";
    irActiveSlot=0;
    for(int i=0;i<6;i++){irButtonPresent[i]=false;irButtonCommands[i]=0;}
    return;
  }
  const IrSavedProfile& chosen=irProfiles[index];
  irActiveSlot=chosen.slot;
  irName=chosen.name;
  irProfileAddress=chosen.address;
  irProfileSamsung=chosen.samsung;
  for(int i=0;i<6;i++){
    irButtonCommands[i]=chosen.commands[i];
    irButtonPresent[i]=chosen.present[i];
  }
  irProfileLoaded=true;
  irLibrarySelection=(int)index;
}
static bool irSelectProfile(size_t index){
  if(index>=irProfiles.size())return false;
  // Do not activate a different profile if NVS could not retain the choice.
  if(!configReplaceSection("IR_LIBRARY",
    "SLOT="+String(irProfiles[index].slot)+"\n"))return false;
  irApplyProfile(index);
  irNotice="Selected "+irName;
  return true;
}
static void irLoadLibrary(){
  irProfiles.clear();
  for(int slot=1;slot<=IR_LIBRARY_SLOTS;slot++){
    IrSavedProfile parsed;
    if(irParseProfile(slot,parsed))irProfiles.push_back(parsed);
  }
  int savedSlot=1;
  String block=configSection(activeConfig,"IR_LIBRARY");
  int offset=0;
  while(offset<(int)block.length()){
    int end=block.indexOf('\n',offset);
    String row=end<0?block.substring(offset):block.substring(offset,end);
    offset=end<0?block.length():end+1;
    row.trim();
    if(row.startsWith("SLOT=")){
      String value=row.substring(5);
      bool numeric=!value.isEmpty();
      for(char c:value)if(c<'0'||c>'9')numeric=false;
      if(numeric){int requested=value.toInt();if(requested>=1&&requested<=IR_LIBRARY_SLOTS)savedSlot=requested;}
    }
  }
  size_t selected=0;
  for(size_t i=0;i<irProfiles.size();i++)if(irProfiles[i].slot==savedSlot){selected=i;break;}
  irApplyProfile(selected);
  irLibraryScroll=0;
  irNotice=irProfileLoaded?"Loaded "+String(irProfiles.size())+" IR profile(s)":"No saved IR profiles";
}
static void scanDir() {
  entries.clear(); selected=scrollPos=0;
  fileScanError="";
  if(!sdReady){fileScanError="SD not mounted - press R";return;}
  File folder=SD.open(cwd.c_str());
  if(!folder || !folder.isDirectory()){
    if(folder)folder.close();
    fileScanError="Folder unavailable - B/R retry";
    return;
  }
  File f = folder.openNextFile();
  while (f && entries.size() < 512) {
    String name = basenameOf(String(f.name()));
    if (name.length()) entries.push_back({name, f.isDirectory(), (uint64_t)f.size()});
    f.close(); f = folder.openNextFile();
  }
  folder.close();
  std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
    if (a.dir != b.dir) return a.dir > b.dir;
    String x = a.name, y = b.name; x.toLowerCase(); y.toLowerCase(); return x < y;
  });
}
// The launcher uses the approved flash-embedded chrome/red icons unchanged.
// Keep three tools visible and draw only changed tiles when possible.
static const char* const HOME_LABELS[9]={
  "FILES","USB","WIFI","NETWORK","BLUETOOTH",
  "INFRARED","SETTINGS","STATUS","ABOUT"
};
static void drawHomeTile(int slot,int index,bool active,bool iconsOk){
  auto& d=M5Cardputer.Display;
  const int x=7+slot*78,y=24,cx=x+36;
  const uint16_t tileBg=active?0x2002:0x1082;
  // Erase the old focus ring/shadow before replacing a tile in place.
  d.fillRect(x-1,y-1,74,82,BG);
  d.fillRoundRect(x,y,72,79,7,tileBg);
  if(iconsOk){
    const uint32_t from=ICON_OFFSETS[index];
    const uint32_t length=ICON_OFFSETS[index+1]-from;
    d.drawJpg(iconJpgStart+from,length,x+4,y+3);
  }else{
    // Keep the launcher navigable even if an asset fails validation.
    d.drawRoundRect(x+11,y+10,50,42,5,0x8410);
    d.setTextColor(FG,tileBg);
    d.drawCenterString("?",cx,y+24);
  }
  d.drawRoundRect(x,y,72,79,7,active?MENU_RED:MENU_EDGE);
  if(active)d.drawRoundRect(x+1,y+1,70,77,6,MENU_RED_DARK);
  d.drawFastHLine(x+15,y+59,42,active?MENU_RED_DARK:MENU_EDGE);
  d.setTextColor(active?0xFFFF:FG,tileBg);
  d.drawCenterString(HOME_LABELS[index],cx,y+63);
  if(active)d.fillRoundRect(x+24,y+75,24,2,1,MENU_RED);
}
static void drawHome(){
  header("TOOLS");
  auto& d=M5Cardputer.Display;
  const int first=(homeIndex/3)*3;
  const bool iconsOk=(uint32_t)((uintptr_t)iconJpgEnd-
                                 (uintptr_t)iconJpgStart)>=ICON_OFFSETS[9];
  static int previousFirst=-1,previousSelection=-1;
  const bool samePage=uiRefreshInPlace && first==previousFirst &&
                      previousSelection>=first &&
                      previousSelection<first+3;
  if(!samePage){
    for(int slot=0;slot<3;++slot)
      drawHomeTile(slot,first+slot,homeIndex==first+slot,iconsOk);
  }else if(previousSelection!=homeIndex){
    drawHomeTile(previousSelection-first,previousSelection,false,iconsOk);
    drawHomeTile(homeIndex-first,homeIndex,true,iconsOk);
  }
  previousFirst=first;
  previousSelection=homeIndex;

  // Fixed groups keep the icons stationary while moving within a page.
  // The strip provides group context, tool number and battery at a glance.
  static const char* const groups[]={"FILES + WIFI","NETWORK + RADIO","SYSTEM"};
  d.fillRect(0,104,240,16,BG);
  const uint16_t leftInk=homeIndex>0?MENU_RED:0x4208;
  const uint16_t rightInk=homeIndex<8?MENU_RED:0x4208;
  d.drawLine(17,107,12,112,leftInk);
  d.drawLine(12,112,17,117,leftInk);
  d.drawLine(223,107,228,112,rightInk);
  d.drawLine(228,112,223,117,rightInk);
  d.setTextColor(FG,BG);
  d.drawString(String(homeIndex+1)+"/9",32,105);
  d.drawCenterString(groups[first/3],120,105);
  const int battery=constrain((int)M5.Power.getBatteryLevel(),0,100);
  d.setTextColor(battery<=5?MENU_RED:battery<=15?WARN:MUTED,BG);
  d.drawRightString(String(battery)+"%",210,105);
  for(int i=0;i<9;++i)
    d.fillRoundRect(74+i*12,116,8,2,1,i==homeIndex?MENU_RED:0x4208);
  footer("LEFT/RIGHT select  ENTER open  G0");
}
static void drawFiles() {
  header("FILES");
  if(uiRefreshInPlace)M5Cardputer.Display.fillRect(3,37,234,80,BG);
  line(23, cwd.length()>38 ? "..."+cwd.substring(cwd.length()-35) : cwd, false, ACCENT);
  if (!sdReady) { line(54, "SD not mounted", false, WARN); footer("G0 menu  R retry"); return; }
  if(fileScanError.length())line(51,fileScanError,false,WARN);
  else if(entries.empty())line(51,"(empty directory)",false,MUTED);
  for (int r=0; r<6; ++r) {
    size_t i = scrollPos + r; if (i>=entries.size()) break;
    const auto& e=entries[i];
    String label=String(e.dir ? "> " : "  ")+e.name;
    if (label.length()>32) label=label.substring(0,29)+"...";
    line(39+r*13, label, selected==i);
  }
  scrollIndicator((int)entries.size(),6,(int)scrollPos,37,77);
  footer("Arrows  B back  M disk/format");
}
static void drawWifiPassword() {
  header("WIFI PASSWORD");
  line(23, "Network:", false, ACCENT);
  line(38, wifiTarget.substring(0,34));
  line(57, "Password:", false, ACCENT);
  // Deliberately show entered password characters, as requested.
  line(72, wifiPassword.substring(wifiPassword.length()>34?wifiPassword.length()-34:0));
  footer("Enter connect  Fn+` cancel");
}
static void drawWifiConnecting() {
  header("WIFI CONNECT");
  line(32, wifiTarget.substring(0,34), false, ACCENT);
  line(56, "Connecting...");
  footer("G0 cancel and return home");
}
static void beginWifiConnection() {
  wifiPauseAutomaticConnection();
  WiFi.mode(WIFI_STA);
  WiFi.begin(wifiTarget.c_str(),wifiPassword.c_str());
  // Hold credentials in RAM until explicitly saved or replaced.
  wifiConnectStarted=millis();
  screen=Screen::WifiConnecting;
  drawWifiConnecting();
}
static void showWifiConnectionResult(bool connected) {
  screen=Screen::Wifi;
  // Re-enable normal reconnection only once a manual connection succeeds.
  WiFi.setAutoReconnect(connected);
  wifiAutoNextAt=millis()+WIFI_AUTO_RETRY_MS;
  if (!connected) wifiPassword="";
  scanStatus=connected ? String("Connected: ")+WiFi.localIP().toString() : "Connection failed - E edit password";
  draw();
}

static void drawScan(bool wifi) {
  header(wifi ? "WIFI SCAN" : "BLUETOOTH BLE");
  if(uiRefreshInPlace)M5Cardputer.Display.fillRect(3,34,234,82,BG);
  if (wifi && WiFi.status()==WL_CONNECTED)
    line(21, String("Connected: ")+WiFi.SSID().substring(0,18),false,ACCENT);
  else line(21,scanStatus,false,ACCENT);
  if(scanEntries.empty() && !scanStatus.startsWith("Scanning"))
    line(55,wifi?"No WiFi networks found":"No BLE devices found",false,MUTED);
  for (int row=0;row<6;++row) {
    size_t n=scanScroll+row;
    if(n>=scanEntries.size()) break;
    const auto& e=scanEntries[n];
    String label=String(e.secured?"* ":"  ")+e.label;
    if (label.length()>23) label=label.substring(0,20)+"...";
    label+=" "+String(e.rssi)+"dBm";
    line(36+row*13,label,n==scanSelection);
  }
  scrollIndicator((int)scanEntries.size(),6,(int)scanScroll,34,79);
  footer(wifi ? "Enter join E edit P save L load" : "Enter details R rescan B back");
}
static String hardwareAddress(esp_mac_type_t type) {
  uint8_t mac[6] = {0};
  if (esp_read_mac(mac, type) != ESP_OK) return "Unavailable";
  char result[18];
  snprintf(result, sizeof(result), "%02X:%02X:%02X:%02X:%02X:%02X",
           mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
  return String(result);
}
static void drawStatus() {
  header("STATUS");
  const bool connected=WiFi.status()==WL_CONNECTED;
  String ssid=connected?WiFi.SSID():"Not connected";
  if(ssid.length()>30)ssid=ssid.substring(0,27)+"...";
  String rows[]={
    "WiFi: "+ssid,
    "IP: "+(connected?WiFi.localIP().toString():String("Not connected")),
    "WiFi MAC:",
    hardwareAddress(ESP_MAC_WIFI_STA),
    "Bluetooth MAC:",
    hardwareAddress(ESP_MAC_BT),
    "SD card:",
    sdReady?String((uint32_t)(SD.cardSize()/1048576ULL))+" MiB total":"Not mounted",
    sdReady?String((uint32_t)(SD.usedBytes()/1048576ULL))+" MiB used":"--",
    sdReady?String((uint32_t)((SD.cardSize()-SD.usedBytes())/1048576ULL))+" MiB free":"--",
    "Free heap: "+String(ESP.getFreeHeap()/1024)+" KiB",
    "Min heap: "+String(ESP.getMinFreeHeap()/1024)+" KiB",
    "Heap size: "+String(ESP.getHeapSize()/1024)+" KiB",
    "Battery: "+String(M5.Power.getBatteryLevel())+"%",
    "Battery voltage: "+String(M5.Power.getBatteryVoltage())+" mV",
    "Firmware: "+String(M5KNIFE_VERSION),
    "Build: "+String(M5KNIFE_BUILD),
    "Clock:",
    []()->String {struct tm t; if(!getLocalTime(&t,10))return "Not synchronised";char b[28];strftime(b,sizeof(b),"%Y-%m-%d %H:%M:%S",&t);return String(b);}()
  };
  const int total=sizeof(rows)/sizeof(rows[0]);
  if(statusScroll>total-7)statusScroll=total-7;
  if(statusScroll<0)statusScroll=0;
  for(int i=0;i<7 && statusScroll+i<total;++i){
    const int n=statusScroll+i;
    line(22+i*14,rows[n].substring(0,37),false,
      (n==0||n==6||n==10||n==13)?ACCENT:FG);
  }
  scrollIndicator(total,7,statusScroll);
  footer("Arrows scroll R refresh B back");
}
static void drawAbout() {
  header("ABOUT");
  const String version=String("Version ")+M5KNIFE_VERSION;
  const String build=String("Built: ")+M5KNIFE_BUILD;
  const char* rows[]={
    "M5Knife",
    version.c_str(),
    build.c_str(),
    "GitHub QR: Enter / Q",
    "M5Stack Cardputer Adv",
    "Multi-function toolkit",
    "",
    "Developed by:",
    "Tony Blews",
    "",
    "License: MIT",
    "",
    "GitHub repository:",
    "ReconditeBox/M5Knife",
    "",
    "Built with:",
    "Arduino / PlatformIO",
    "M5Cardputer / M5Unified",
    "M5GFX / IRremote",
    "",
    "github.com/ReconditeBox/",
    "M5Knife"
  };
  constexpr int count=sizeof(rows)/sizeof(rows[0]);
  if(aboutScroll>count-7)aboutScroll=count-7;
  if(aboutScroll<0)aboutScroll=0;
  for(int i=0;i<7 && aboutScroll+i<count;++i){
    int n=aboutScroll+i;
    line(22+i*14,rows[n],n==3,
      (n==0 || n==3 || n==7 || n==10 || n==12 || n==15)?ACCENT:FG);
  }
  scrollIndicator(count,7,aboutScroll);
  footer("Arrows scroll Enter/Q QR B back");
}
// Offline QR: the code encodes the public repository URL; no network is needed.
static void drawAboutQr() {
  auto& d=M5Cardputer.Display;
  static constexpr const char* REPO_URL="https://github.com/ReconditeBox/M5Knife";
  d.fillScreen(BG);
  d.fillRect(1,1,132,132,0xFFFF);
  d.qrcode(REPO_URL,17,17,100,4);
  d.setTextSize(1);
  d.setTextColor(ACCENT,BG);
  d.drawString("M5KNIFE",140,8);
  d.setTextColor(FG,BG);
  d.drawString("GitHub project",140,28);
  d.drawString("Scan to open",140,46);
  d.drawString("github.com",140,68);
  d.drawString("ReconditeBox/",140,82);
  d.drawString("M5Knife",140,96);
  d.setTextColor(MUTED,BG);
  d.drawString("B/Enter back",140,117);
}
static void drawIrMenu() {
  header("INFRARED");
  line(26,"NEC / Samsung - "+String(irProfiles.size())+" saved",false,ACCENT);
  const char* options[]={"Manual transmit","Remote control","Remote library","IR information"};
  for(int i=0;i<4;++i) line(45+i*16,options[i],irMenuIndex==i);
  footer("Up/Down choose Enter B/G0 back");
}
static void drawIrLibrary(){
  header("IR LIBRARY");
  line(21,"Saved: "+String(irProfiles.size())+" / "+String(IR_LIBRARY_SLOTS),false,ACCENT);
  if(irProfiles.empty()){
    line(47,"No saved remote profiles");
    line(64,"Import M5KNIFE.CFG",false,MUTED);
    line(79,"with [REMOTE] sections",false,MUTED);
  }else{
    const int first=irLibraryScroll;
    for(int row=0;row<6 && first+row<(int)irProfiles.size();row++){
      int index=first+row;
      const IrSavedProfile& p=irProfiles[index];
      String label=(irActiveSlot==p.slot?"* ":"  ")+p.name.substring(0,19)+
        (p.samsung?" [S]":" [N]");
      line(36+row*13,label,index==irLibrarySelection);
    }
  }
  scrollIndicator((int)irProfiles.size(),6,irLibraryScroll,34,79);
  footer("Arrows select Enter use B back");
}
static void drawIrManual() {
  header("IR TRANSMIT");
  line(24,"Protocol: NEC",false,ACCENT);
  line(43,"Address: 0x"+String(irAddress,HEX));
  line(59,"Command: 0x"+String(irCommand,HEX));
  line(77,irNotice.substring(0,35),false,MUTED);
  footer("A addr C cmd Enter SEND B back");
}
static void drawIrEdit() {
  header(irEditField==0?"IR ADDRESS":"IR COMMAND");
  line(30,"Hex value:",false,ACCENT);
  line(52,irEditText);
  line(80,irEditField==0?"0x0000 to 0xFFFF":"0x00 to 0xFF",false,MUTED);
  footer("Enter OK  Del erase  Fn+` back");
}
static void drawIrRemote() {
  header("IR REMOTE");
  line(21,(irName+(irProfileSamsung?" [SAM]":" [NEC]")).substring(0,32),false,ACCENT);
  for(int i=0;i<6;++i) {
    String name=String(irButtonNames[i])+(irButtonPresent[i]?"":" (unset)");
    line(36+i*13,name,irRemoteSelection==i);
  }
  footer("Up/Down choose Enter send L library");
}
static void drawNetworkMenu() {
  header("NETWORK");
  const char* options[]={"Network info","DNS lookup","Ping","TCP port scan",
                        "LAN scanner","HTTP File Server","HTTP Hotspot",
                        "Connection Logger"};
  constexpr int total=8,visible=7;
  const int first=std::max(0,netMenuIndex-visible+1);
  if(uiRefreshInPlace)M5Cardputer.Display.fillRect(3,19,237,101,BG);
  for(int i=0;i<visible && first+i<total;++i)
    line(21+i*14,options[first+i],first+i==netMenuIndex);
  scrollIndicator(total,visible,first);
  footer("Up/Down  Enter select  B/G0 back");
}
// Short, stable per-device mDNS name based on the last three bytes of
// the factory Wi-Fi station MAC. This is practical for local networks;
// as with any shortened MAC suffix, global uniqueness is not guaranteed.
static String httpDeviceHostname(){
  uint8_t mac[6]={};
  if(esp_read_mac(mac,ESP_MAC_WIFI_STA)!=ESP_OK) return String();
  if(!(mac[0]|mac[1]|mac[2]|mac[3]|mac[4]|mac[5])) return String();
  char hostname[21];
  snprintf(hostname,sizeof(hostname),"m5knife-%02x%02x%02x",
           mac[3],mac[4],mac[5]);
  return String(hostname);
}
static String httpServerIp(){
  return (httpHotspotActive?WiFi.softAPIP():WiFi.localIP()).toString();
}
static String httpPortSuffix(){
  return httpPort==80?String():":"+String(httpPort);
}
static String httpServerUrl(){
  return "http://"+httpServerIp()+httpPortSuffix();
}
static String hotspotQrEscape(String value){
  value.replace("\\","\\\\");
  value.replace(";","\\;");
  value.replace(",","\\,");
  value.replace(":","\\:");
  return value;
}
static void drawHttpQr(){
  auto& d=M5Cardputer.Display;
  const bool join=httpHotspotActive && httpQrMode==1;
  const String ip=httpServerIp();
  const String qr=join?
    "WIFI:T:WPA;S:"+hotspotQrEscape(hotspotSsid)+";P:"+hotspotQrEscape(hotspotPassword)+";;":
    httpServerUrl();
  d.fillScreen(BG);
  d.fillRect(1,1,132,132,0xFFFF);
  // Use enough QR modules for long custom access-point credentials.
  const uint8_t version=join?(qr.length()<=50?4:qr.length()<=80?6:8):
                            (qr.length()<=22?2:4);
  d.qrcode(qr.c_str(),17,17,100,version);
  d.setTextSize(1);
  d.setTextColor(ACCENT,BG);
  d.drawString(join?"JOIN WIFI":"HTTP FILES",140,8);
  d.setTextColor(FG,BG);
  d.drawString(join?"Scan to join":"Scan to open",140,27);
  if(join){
    d.drawString(hotspotSsid.substring(0,16),140,46);
    d.drawString("Then Q for URL",140,64);
  }else{
    d.drawString("http://",140,46);
    d.drawString(ip,140,60);
    d.drawString("Port: "+String(httpPort),140,75);
  }
  d.setTextColor(MUTED,BG);
  d.drawString("Q/Enter next",140,90);
  d.drawString("B/G0 stop",140,107);
}
static void drawHttpFiles(){
  if(httpQrMode!=0){drawHttpQr();return;}
  header(httpHotspotActive?"HTTP HOTSPOT":"HTTP FILES");
  if(httpHotspotActive){
    line(22,"WiFi: "+hotspotSsid.substring(0,28),false,ACCENT);
    line(35,"WiFi key: "+hotspotPassword.substring(0,24));
    line(48,"URL: "+httpServerUrl());
  }else{
    line(22,httpMdnsActive?"http://"+httpMdnsHostname+".local"+httpPortSuffix():"mDNS unavailable",false,
         httpMdnsActive?ACCENT:WARN);
    line(36,"IP: "+httpServerUrl());
  }
  auto& d=M5Cardputer.Display;
  d.setTextSize(1);
  d.setTextColor(ACCENT,BG);
  d.drawString("ACCESS CODE",9,70);
  d.setTextColor(MUTED,BG);
  d.drawRightString("NEW EACH START",232,70);
  d.drawRoundRect(5,80,230,37,5,MENU_EDGE);
  // Preserve the six large digits and the entire 6-digit authentication flow.
  d.setTextColor(0xFFFF,BG);
  d.setTextSize(4);
  d.drawCenterString(httpAccessCode,120,84);
  d.setTextSize(1);
  footer(httpHotspotActive?"Q join / URL QR  G0 stop":
                            "Q QR  R refresh  G0 stop");
}
static void stopHttpFiles(){
  httpQrMode=0;
  if(httpFindOpenFolder)httpFindOpenFolder.close();
  httpFindDirs.clear();httpFindLower="";httpFindNext=0;
  ++httpFindToken; // Cancel any browser polling from the previous session.
  if(httpMdnsActive){MDNS.end();httpMdnsActive=false;}
  httpMdnsHostname="";
  httpFailedLogins=0;httpFailureWindowAt=0;httpLockedUntil=0;
  httpAccessCode="";
  for(auto& session:httpSessions){session.token="";session.lastUsed=0;}
  if(httpRunning){
    if(httpUploadFile){httpUploadFile.close();SD.remove(httpUploadPath.c_str());}
    if(httpFiles)httpFiles->stop();
    httpRunning=false;
  }
  if(httpFiles){delete httpFiles;httpFiles=nullptr;}
  if(httpHotspotActive){
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    httpHotspotActive=false;
    autoConnectWifi();
  }
}
static bool httpValidPath(const String& path){
  if(!path.startsWith("/")||path.length()>180||path.indexOf('\\')>=0)return false;
  String part="";
  for(size_t i=1;i<=path.length();++i){
    char c=i<path.length()?path[i]:'/';
    if(c=='/'){
      if(part=="."||part==".."||part.length()>100)return false;
      part="";
    }else{
      if((unsigned char)c<32||c==':'||c=='*'||c=='?'||c=='<'||c=='>'||c=='|'||c=='"')return false;
      part+=c;
    }
  }
  return true;
}
static bool httpValidName(const String& name){
  return name.length()>0 && name.length()<=80 && name!="." && name!=".." &&
    name.indexOf('/')<0 && httpValidPath("/"+name);
}
static String httpChild(const String& parent,const String& name){
  return parent=="/"?"/"+name:parent+"/"+name;
}
static String httpEscape(const String& input){
  String out;
  for(char c:input){
    if(c=='&')out+="&amp;";
    else if(c=='<')out+="&lt;";
    else if(c=='>')out+="&gt;";
    else if(c=='"')out+="&quot;";
    else if(c=='\'')out+="&#39;";
    else out+=c;
  }
  return out;
}
static String httpUrlEncode(const String& input){
  const char* hex="0123456789ABCDEF";String out;
  for(unsigned char c:input){
    if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||
       (c>='0'&&c<='9')||c=='-'||c=='_'||c=='.'||c=='~'||c=='/')
      out+=(char)c;
    else {out+='%';out+=hex[c>>4];out+=hex[c&15];}
  }
  return out;
}
// PIN-only browser login, with rate limiting and an unpredictable session
// cookie. No HTTP Basic credentials, username prompt or stored PIN in the
// browser. This is still plain HTTP: keep the server on trusted LANs only.
static void httpPrivateHeaders(){
  httpFiles->sendHeader("Cache-Control","no-store");
  httpFiles->sendHeader("X-Frame-Options","DENY");
  httpFiles->sendHeader("X-Content-Type-Options","nosniff");
  httpFiles->sendHeader("Referrer-Policy","no-referrer");
}
static bool httpLoginLocked(){
  const uint32_t now=millis();
  if(httpLockedUntil && (int32_t)(httpLockedUntil-now)>0)return true;
  if(httpLockedUntil){httpLockedUntil=0;httpFailedLogins=0;httpFailureWindowAt=0;}
  return false;
}
static String httpMakeSessionToken(){
  char token[33];
  const unsigned long a=(unsigned long)esp_random(), b=(unsigned long)esp_random();
  const unsigned long c=(unsigned long)esp_random(), d=(unsigned long)esp_random();
  snprintf(token,sizeof(token),"%08lx%08lx%08lx%08lx",a,b,c,d);
  return String(token);
}
static String httpCookieToken(){
  // Header collection is explicitly enabled in startHttpFiles().
  String all=httpFiles->header("Cookie");
  if(all.length()>1024)return String();
  size_t from=0;
  while(from<all.length()){
    const int end=all.indexOf(';',from);
    String part=all.substring(from,end<0?all.length():(size_t)end);
    part.trim();
    if(part.startsWith("M5K_SESSION=")){
      String token=part.substring(strlen("M5K_SESSION="));
      if(token.length()!=32)return String();
      for(char c:token)if(!isxdigit((unsigned char)c))return String();
      return token;
    }
    if(end<0)break;
    from=(size_t)end+1;
  }
  return String();
}
static int httpSessionIndex(){
  const String token=httpCookieToken();
  if(token.isEmpty())return -1;
  const uint32_t now=millis();
  for(size_t i=0;i<4;++i){
    HttpSession& session=httpSessions[i];
    if(session.token.isEmpty())continue;
    if((uint32_t)(now-session.lastUsed)>HTTP_SESSION_IDLE_MS){
      session.token="";continue;
    }
    if(session.token==token){session.lastUsed=now;return (int)i;}
  }
  return -1;
}
static void httpLoginPage(bool incorrect=false){
  httpPrivateHeaders();
  String page=R"M5HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>M5Knife - Sign in</title><style>
:root{color-scheme:dark}*{box-sizing:border-box}
body{margin:0;min-height:100vh;background:#0a1118;color:#e3ebed;display:grid;
place-items:center;font:16px system-ui,Arial,sans-serif;padding:16px}
main{width:min(100%,380px);padding:30px;background:#111e27;border:1px solid #304653;border-radius:12px}
h1{color:#65e8aa;margin:0 0 9px}p{color:#a2b3bd;line-height:1.5}
label{display:block;margin:22px 0 6px}input,button{width:100%;border-radius:6px;padding:13px;
font:inherit}input{background:#0a1118;color:#fff;border:1px solid #55717c;
font-size:24px;text-align:center;letter-spacing:.20em}button{margin-top:16px;background:#16864f;
color:white;border:1px solid #29b977;font-weight:bold;cursor:pointer}
.error{color:#ff8187}</style></head><body><main><h1>M5Knife</h1>
<p>Enter the six-digit access code displayed on your Cardputer.</p>)M5HTML";
  if(incorrect)page+="<p class='error' role='alert'>Incorrect code. Please try again.</p>";
  page+=R"M5HTML(<form method="post" action="/login" autocomplete="off">
<label for="code">Access code</label>
<input id="code" name="code" type="password" inputmode="numeric" pattern="[0-9]{6}"
minlength="6" maxlength="6" autocomplete="off" required autofocus>
<button type="submit">Unlock file server</button></form>
</main></body></html>)M5HTML";
  httpFiles->send(incorrect?401:200,"text/html; charset=utf-8",page);
}
static void httpLoginGet(){
  if(httpSessionIndex()>=0){
    httpPrivateHeaders();httpFiles->sendHeader("Location","/",true);
    httpFiles->send(303,"text/plain","");return;
  }
  httpLoginPage(false);
}
static void httpLoginPost(){
  httpPrivateHeaders();
  if(httpLoginLocked()){
    httpFiles->sendHeader("Retry-After","60");
    httpFiles->send(429,"text/plain","Too many incorrect codes. Try again in 60 seconds.");
    return;
  }
  const String supplied=httpFiles->arg("code");
  if(httpCredentialsReady && httpCodeValid(httpAccessCode) &&
     httpCodeValid(supplied) && supplied==httpAccessCode){
    httpFailedLogins=0;httpFailureWindowAt=0;
    const uint32_t now=millis();
    // Use the first empty/expired slot or replace the least recently used.
    size_t selected=0;uint32_t oldest=0;
    for(size_t i=0;i<4;++i){
      if(httpSessions[i].token.isEmpty() ||
         (uint32_t)(now-httpSessions[i].lastUsed)>HTTP_SESSION_IDLE_MS){
        selected=i;break;
      }
      const uint32_t age=(uint32_t)(now-httpSessions[i].lastUsed);
      if(age>=oldest){oldest=age;selected=i;}
    }
    httpSessions[selected].token=httpMakeSessionToken();
    httpSessions[selected].lastUsed=now;
    httpFiles->sendHeader("Set-Cookie",String(HTTP_COOKIE_NAME)+"="+
      httpSessions[selected].token+"; Path=/; HttpOnly; SameSite=Strict");
    httpFiles->sendHeader("Location","/",true);
    httpFiles->send(303,"text/plain","");
    return;
  }
  const uint32_t now=millis();
  if(!httpFailureWindowAt || (uint32_t)(now-httpFailureWindowAt)>60000UL){
    httpFailureWindowAt=now;httpFailedLogins=0;
  }
  if(++httpFailedLogins>=6)httpLockedUntil=now+60000UL;
  if(httpLoginLocked()){
    httpFiles->sendHeader("Retry-After","60");
    httpFiles->send(429,"text/plain","Too many incorrect codes. Try again in 60 seconds.");
  }else httpLoginPage(true);
}
static void httpLogout(){
  // Only the current browser session is invalidated.
  const int index=httpSessionIndex();
  if(index>=0){httpSessions[index].token="";httpSessions[index].lastUsed=0;}
  httpPrivateHeaders();
  httpFiles->sendHeader("Set-Cookie",String(HTTP_COOKIE_NAME)+
    "=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
  httpFiles->sendHeader("Location","/login",true);
  httpFiles->send(303,"text/plain","");
}
static bool httpAuth(){
  httpPrivateHeaders();
  if(httpSessionIndex()>=0)return true;
  const String uri=httpFiles->uri();
  // Browser navigation opens the code page; API requests fail with 401 so
  // scripts never accidentally parse a redirected HTML login as JSON.
  if(uri=="/tree" || uri=="/search-step" || uri=="/history/files" ||
     uri=="/history/csv"){
    httpFiles->send(401,"text/plain","Sign in with the six-digit code first");
  }else if(httpFiles->method()==HTTP_GET){
    httpFiles->sendHeader("Location","/login",true);
    httpFiles->send(303,"text/plain","");
  }else httpFiles->send(401,"text/plain","Sign in with the six-digit code first");
  return false;
}
static String httpFolderArg(){
  String path=httpFiles->hasArg("dir")?httpFiles->arg("dir"):"/";
  return httpValidPath(path)?path:String("");
}
static void httpRedirect(const String& directory){
  httpFiles->sendHeader("Location","/?dir="+httpUrlEncode(directory),true);
  httpFiles->send(303,"text/plain","");
}
static String httpJsonQuote(const String& value){
  String out="\"";
  for(unsigned char c:value){
    if(c=='"'||c=='\\'){out+='\\';out+=(char)c;}
    else if(c=='\n')out+="\\n";
    else if(c=='\r')out+="\\r";
    else if(c<32){char temp[7];snprintf(temp,sizeof(temp),"\\u%04x",(unsigned)c);out+=temp;}
    else out+=(char)c;
  }
  return out+"\"";
}
static void httpTree(){
  if(!httpAuth())return;
  String dir=httpFolderArg();
  if(dir.isEmpty()){httpFiles->send(400,"application/json","[]");return;}
  File folder=SD.open(dir.c_str(),FILE_READ);
  if(!folder||!folder.isDirectory()){
    if(folder)folder.close();
    httpFiles->send(404,"application/json","[]");return;
  }
  String result="[";
  File item=folder.openNextFile();
  int count=0;
  while(item && count<128){
    if(item.isDirectory()){
      String name=String(item.name());
      int slash=name.lastIndexOf('/');if(slash>=0)name=name.substring(slash+1);
      if(httpValidName(name) && httpValidPath(httpChild(dir,name))){
        if(count++)result+=",";
        result+="{\"name\":"+httpJsonQuote(name)+",\"path\":"+httpJsonQuote(httpChild(dir,name))+"}";
      }
    }
    item.close();item=folder.openNextFile();
  }
  folder.close();
  result+="]";
  httpFiles->send(200,"application/json; charset=utf-8",result);
}
static const char* httpInlineType(const String& filename);
// Recursive filename-only search. Each /search-step request examines a single
// directory, allowing the main loop (including G0) to run between requests.
// Limits prevent malicious or very large cards exhausting heap/RAM.
static void httpSearchPage(){
  if(!httpAuth())return;
  String q=httpFiles->arg("q");q.trim();
  if(q.length()<1||q.length()>64){httpFiles->send(400,"text/plain","Enter 1-64 characters");return;}
  for(unsigned char c:q)if(c<32||c==127){httpFiles->send(400,"text/plain","Invalid search");return;}
  if(httpFindOpenFolder)httpFindOpenFolder.close();
  httpFindLower=q;httpFindLower.toLowerCase();
  httpFindDirs.clear();httpFindDirs.push_back("/");
  httpFindNext=httpFindEntries=httpFindMatches=0;
  httpFindTruncated=false;
  const uint32_t token=++httpFindToken;
  String html=R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>M5Knife File Search</title>
<style>:root{color-scheme:dark}body{font:14px system-ui,Arial,sans-serif;background:#0a1118;color:#e3ebed;margin:0;padding:20px}
a{color:#65e8aa}h1{color:#65e8aa}form{display:flex;gap:8px;flex-wrap:wrap;margin:12px 0}
input,button{font:inherit;padding:9px;border-radius:5px;border:1px solid #415765;background:#1a2933;color:#e4eff1}
input{width:min(100%,280px)}button{cursor:pointer;background:#16864f;border-color:#29b977;color:white}
#results{margin-top:18px}article{padding:11px;border-bottom:1px solid #293c48;overflow-wrap:anywhere}
.small{color:#a2b3bd;font-size:12px}</style></head><body><h1>Search SD card</h1>
<p><a href="/">Back to file manager</a></p><form action="/search" method="get">
<input id="term" name="q" maxlength="64" minlength="1" required value=")HTML";
  html+=httpEscape(q);
  html+=R"HTML("><button>Search</button></form>
<p id="progress" aria-live="polite">Searching...</p><div id="results"></div>
<script>
const token=)HTML";
  html+=String(token);
  html+=R"HTML(;
const progress=document.getElementById('progress'),results=document.getElementById('results');
async function searchStep(){
 try{
  const response=await fetch('/search-step?token='+token,{cache:'no-store'});
  if(!response.ok)throw Error(response.status===409?'Search replaced; reload the page':'Search failed');
  const data=await response.json();
  for(const f of data.files){
   const article=document.createElement('article'),link=document.createElement('a');
   link.href='/download?path='+encodeURIComponent(f.path);link.textContent=f.path;
   const size=document.createElement('span');size.className='small';size.textContent='  ('+f.size+' bytes)';
   const parent=document.createElement('a');parent.textContent='  Open folder';
   const slash=f.path.lastIndexOf('/'),directory=slash<=0?'/':f.path.slice(0,slash);
   parent.href='/?dir='+encodeURIComponent(directory);
   article.append(link,size,document.createElement('br'),parent);results.append(article);
  }
  progress.textContent=data.done?(data.matches+' matches in '+data.scanned+' entries'+
    (data.limited?' (limit reached; results incomplete)':'')):
    ('Searching... '+data.scanned+' entries, '+data.matches+' matches');
  if(!data.done)await searchStep();
  else if(data.matches===0)results.textContent='No matching filenames found.';
 }catch(e){progress.textContent=e.message;}
}
searchStep();
</script></body></html>)HTML";
  httpFiles->send(200,"text/html; charset=utf-8",html);
}
static void httpSearchStep(){
  if(!httpAuth())return;
  if(!sdReady || usbActive || !httpRunning){
    if(httpFindOpenFolder)httpFindOpenFolder.close();
    httpFiles->send(503,"text/plain","SD unavailable; search cancelled");return;
  }
  if(!httpFindToken||httpFiles->arg("token")!=String(httpFindToken)||httpFindLower.isEmpty()){
    httpFiles->send(409,"text/plain","Search replaced or expired");return;
  }
  String json="{\"files\":[";
  unsigned emitted=0;
  // Keep each request bounded to 128 directory entries, including when a
  // single directory contains thousands of files.
  if(!httpFindOpenFolder && httpFindNext<httpFindDirs.size() && !httpFindTruncated){
    String dir=httpFindDirs[httpFindNext++];
    httpFindOpenFolder=SD.open(dir.c_str(),FILE_READ);
    if(httpFindOpenFolder && !httpFindOpenFolder.isDirectory())httpFindOpenFolder.close();
  }
  if(httpFindOpenFolder && !httpFindTruncated){
    // Parent path is kept in the queue until its directory handle closes.
    const String dir=httpFindDirs[httpFindNext-1];
    for(int batch=0;batch<128;++batch){
      File item=httpFindOpenFolder.openNextFile();
      if(!item){httpFindOpenFolder.close();break;}
      if(++httpFindEntries>HTTP_FIND_MAX_ENTRIES){
        httpFindTruncated=true;item.close();break;
      }
      String name=String(item.name());const int slash=name.lastIndexOf('/');
      if(slash>=0)name=name.substring(slash+1);
      if(httpValidName(name)){
        const String path=httpChild(dir,name);
        if(httpValidPath(path)){
          if(item.isDirectory()){
            if(httpFindDirs.size()<HTTP_FIND_MAX_DIRS)httpFindDirs.push_back(path);
            else httpFindTruncated=true;
          }else{
            String small=name;small.toLowerCase();
            if(small.indexOf(httpFindLower)>=0){
              if(emitted++)json+=",";
              json+="{\"path\":"+httpJsonQuote(path)+
                    ",\"size\":"+String((uint32_t)item.size())+"}";
              if(++httpFindMatches>=HTTP_FIND_MAX_RESULTS)httpFindTruncated=true;
            }
          }
        }
      }
      item.close();
      if(httpFindTruncated)break;
    }
    if(httpFindTruncated)httpFindOpenFolder.close();
  }
  const bool done=httpFindTruncated||
    (!httpFindOpenFolder && httpFindNext>=httpFindDirs.size());
  if(done && httpFindOpenFolder)httpFindOpenFolder.close();
  json+=String("],\"done\":")+(done?"true":"false")+
    ",\"limited\":"+(httpFindTruncated?"true":"false")+
    ",\"scanned\":"+String((uint32_t)httpFindEntries)+
    ",\"matches\":"+String((uint32_t)httpFindMatches)+"}";
  httpFiles->send(200,"application/json; charset=utf-8",json);
}
// Connection History is read-only and entirely browser-rendered. Serving
// HTML from flash and streaming individual CSVs avoids large ESP32 RAM use.
static bool httpHistoryLogName(const String& name){
  if(name=="CONNECT.CSV")return true;  // old logger recordings
  if(name.length()<16 || name.length()>90 ||
     !name.startsWith("CONNECT_") || !name.endsWith(".CSV"))return false;
  for(size_t i=0;i<name.length();++i){
    const char c=name[i];
    if(!((c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'))return false;
  }
  return true;
}
static void httpHistoryPage(){
  if(!httpAuth())return;
  httpFiles->send_P(200,PSTR("text/html; charset=utf-8"),CONNECTION_HISTORY_HTML);
}
static void httpHistoryFiles(){
  if(!httpAuth())return;
  if(!sdReady || usbActive){httpFiles->send(503,"text/plain","SD unavailable");return;}
  String arg=httpFiles->hasArg("page")?httpFiles->arg("page"):"0";
  if(arg.isEmpty() || arg.length()>2){httpFiles->send(400,"text/plain","Invalid page");return;}
  for(char c:arg)if(c<'0'||c>'9'){httpFiles->send(400,"text/plain","Invalid page");return;}
  const unsigned page=(unsigned)arg.toInt();
  if(page>79){httpFiles->send(400,"text/plain","Page out of range");return;}
  const size_t first=page*32, PAGE_SIZE=32;
  File folder=SD.open("/");
  if(!folder || !folder.isDirectory()){
    if(folder)folder.close();
    httpFiles->send(503,"text/plain","SD root unavailable");return;
  }
  String json="{\"names\":[";
  size_t found=0,saved=0,scanned=0;
  bool more=false;
  File item=folder.openNextFile();
  while(item && scanned++<10000){
    const bool isDir=item.isDirectory();
    String name=String(item.name());
    item.close();
    const int slash=name.lastIndexOf('/');
    if(slash>=0)name=name.substring(slash+1);
    if(!isDir && httpHistoryLogName(name)){
      if(found>=first){
        if(saved>=PAGE_SIZE){more=true;break;}
        if(saved++)json+=",";
        json+="\""+name+"\"";
      }
      ++found;
    }
    item=folder.openNextFile();
  }
  if(item)item.close();
  folder.close();
  json+=more?"] ,\"has_more\":true}":"] ,\"has_more\":false}";
  httpFiles->send(200,"application/json; charset=utf-8",json);
}
static void httpHistoryCsv(){
  if(!httpAuth())return;
  if(!sdReady || usbActive){httpFiles->send(503,"text/plain","SD unavailable");return;}
  const String name=httpFiles->arg("name");
  if(!httpHistoryLogName(name)){
    httpFiles->send(400,"text/plain","Invalid connection log name");return;
  }
  const String path="/"+name;
  File f=SD.open(path.c_str(),FILE_READ);
  if(!f || f.isDirectory()){
    if(f)f.close();
    httpFiles->send(404,"text/plain","Log not found");return;
  }
  httpFiles->sendHeader("Content-Disposition","attachment; filename=\""+name+"\"");
  httpFiles->streamFile(f,"text/csv; charset=utf-8");
  f.close();
}

static void httpPage(){
  if(!httpAuth())return;
  ++httpRequests;
  String dir=httpFolderArg();
  if(dir.isEmpty()){httpFiles->send(400,"text/plain","Invalid path");return;}
  // 32 rows per page keep HTML memory usage bounded on the ESP32-S3.
  // Invalid/overlong paths are excluded consistently with other endpoints.
  static constexpr uint32_t PAGE_SIZE=32;
  static constexpr uint32_t MAX_PAGE=127;
  String pageArg=httpFiles->hasArg("page")?httpFiles->arg("page"):"0";
  if(pageArg.isEmpty()||pageArg.length()>3){httpFiles->send(400,"text/plain","Invalid page");return;}
  for(char c:pageArg)if(c<'0'||c>'9'){
    httpFiles->send(400,"text/plain","Invalid page");return;
  }
  const uint32_t page=(uint32_t)pageArg.toInt();
  if(page>MAX_PAGE){httpFiles->send(400,"text/plain","Page out of range");return;}
  File folder=SD.open(dir.c_str(),FILE_READ);
  if(!folder||!folder.isDirectory()){
    if(folder)folder.close();
    httpFiles->send(404,"text/plain","Directory not found");return;
  }
  String html=R"HTML(<!doctype html><html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>M5Knife File Server</title><style>
:root{color-scheme:dark}*{box-sizing:border-box}
body{margin:0;background:#0a1118;color:#e3ebed;font:14px system-ui,Arial,sans-serif}
header{height:65px;display:flex;align-items:center;gap:20px;padding:0 22px;border-bottom:1px solid #253743;background:#101d25}
.brand{color:#63e6a0;font-size:24px;font-weight:700}.sub{color:#9baeba;font-size:17px}
.layout{display:grid;grid-template-columns:265px minmax(0,1fr);min-height:calc(100vh - 65px)}
aside{background:#101b23;border-right:1px solid #253743;padding:18px 12px;overflow:auto}
main{padding:20px;min-width:0}.card{border:1px solid #293c48;border-radius:8px;background:#111e27}
.muted{color:#a2b3bd}.capacity{height:9px;background:#273944;border-radius:8px;margin:10px 0;overflow:hidden}
.capacity>div{background:#46c88b;height:100%}
.tree{margin:10px 0;padding:0;list-style:none}.tree ul{padding-left:18px;margin:3px 0;list-style:none}
.tree li{padding:2px 0}.node{display:flex;align-items:center;gap:5px}
.toggle{border:0;background:none;color:#a4b9c7;cursor:pointer;width:24px;padding:3px;font-size:13px}
.folder{color:#e7bb62}.tree a{padding:6px 5px;text-decoration:none;color:#d9e7e9;border-radius:4px;flex:1;overflow-wrap:anywhere}
.tree a.current{background:#184b3b;color:#78f0b1}
.path{padding:13px;margin-bottom:14px;color:#c5d9e0;overflow-wrap:anywhere}
a{color:#65e8aa}.toolbar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:16px}
button,.btn,input{font:inherit;border:1px solid #415765;border-radius:5px;background:#1a2933;color:#e4eff1;padding:8px 11px}
button,.btn{cursor:pointer}.primary{background:#16864f;border-color:#29b977;color:white}
input{max-width:180px}.toolbar form{display:flex;align-items:center;gap:5px;flex-wrap:wrap}
table{width:100%;border-collapse:collapse}th,td{padding:12px;border-bottom:1px solid #263743;text-align:left}
th{background:#1b2a35;color:#b5c6cd}td.actions{min-width:190px}td.actions form{display:inline-flex;margin:2px;gap:4px;align-items:center}
td.actions input{width:112px}tbody tr:hover{background:#152a32}
.file{color:#e5edf0;text-decoration:none}.filename{overflow-wrap:anywhere}.tiny{font-size:12px}
@media(max-width:750px){.layout{grid-template-columns:1fr}aside{border-right:0;border-bottom:1px solid #253743}main{padding:12px}td.actions{min-width:0}table{font-size:12px}th,td{padding:7px}}
</style></head><body><header><div class="brand">M5Knife</div><span class="sub">HTTP File Server</span></header>
<div class="layout"><aside><b>▣ SD Card</b>)HTML";
  const uint64_t capacity=SD.cardSize(),used=SD.usedBytes();
  html+="<p class='muted'>"+String((uint32_t)(used/1048576ULL))+" / "+String((uint32_t)(capacity/1048576ULL))+" MiB used</p>";
  html+="<div class='capacity'><div style='width:"+String(capacity?(unsigned)(used*100/capacity):0)+"%'></div></div>";
  html+=R"HTML(<b>Folders</b><ul class="tree" id="folderTree"><li><div class="node"><button class="toggle" type="button" id="rootToggle" aria-label="Expand root">▸</button><span class="folder">📁</span><a href="/?dir=%2F" id="rootLink">SD card /</a></div><ul id="rootChildren" hidden></ul></li></ul>
<p class="muted tiny">Click a triangle to expand a branch; click a name to open it.</p></aside><main>)HTML";
  html+="<div class='card path'>▱ SD card "+httpEscape(dir)+"</div>";
  html+="<div class='toolbar'><form action='/search' method='get'>"
        "<input name='q' placeholder='Search filenames on SD' maxlength='64' "
        "minlength='1' required style='max-width:250px;width:210px'>"
        "<button class='primary'>Search</button></form>"
        "<a class='btn' href='/history'>Connection History</a>"
        "<form method='post' action='/logout'><button>Log out</button></form></div>";
  html+="<div class='toolbar'><form action='/upload?dir="+httpUrlEncode(dir)+
    "' method='post' enctype='multipart/form-data'><input type='file' name='file' required><button class='primary'>↑ Upload</button></form>";
  html+="<form action='/mkdir' method='post'><input type='hidden' name='dir' value='"+httpEscape(dir)+
    "'><input name='name' placeholder='New folder' maxlength='80' required><button>+ New folder</button></form>";
  html+="<a class='btn' href='/?dir="+httpUrlEncode(dir)+"'>↻ Refresh</a></div>";
  if(dir!="/"){
    int last=dir.lastIndexOf('/');String parent=last<=0?"/":dir.substring(0,last);
    html+="<p><a href='/?dir="+httpUrlEncode(parent)+"'>↑ Parent directory</a></p>";
  }
  html+="<div class='card'><table><thead><tr><th>Name</th><th>Size</th><th>Actions</th></tr></thead><tbody>";
  File item=folder.openNextFile();
  uint32_t validSeen=0, count=0;
  bool hasMore=false;
  const uint32_t firstRow=page*PAGE_SIZE;
  while(item){
    String name=String(item.name());int slash=name.lastIndexOf('/');
    if(slash>=0)name=name.substring(slash+1);
    String path=httpChild(dir,name);
    if(httpValidName(name) && httpValidPath(path)){
      if(validSeen++<firstRow){item.close();item=folder.openNextFile();continue;}
      if(count>=PAGE_SIZE){hasMore=true;item.close();break;}
      ++count;
      String url=httpUrlEncode(path);
      html+="<tr><td class='filename'>";
      if(item.isDirectory())html+="📁 <a class='file' href='/?dir="+url+"'>"+httpEscape(name)+"</a>";
      else {
        const bool preview=httpInlineType(name)!=nullptr;
        html+="▤ <a class='file' href='/download?path="+url+(preview?"&view=1":"")+
          "'"+(preview?" target='_blank' rel='noopener'":"")+">"+httpEscape(name)+"</a>";
      }
      html+="</td><td class='muted'>";
      if(item.isDirectory())html+="—";
      else html+=String((uint32_t)item.size())+" B";
      html+="</td><td class='actions'>";
      if(!item.isDirectory())html+="<a href='/download?path="+url+"'>↓ Download</a> ";
      html+="<form action='/rename' method='post'><input type='hidden' name='path' value='"+
        httpEscape(path)+"'><input name='name' placeholder='Rename to...' required maxlength='80'><button>Rename</button></form>";
      html+="<form action='/delete' method='post' onsubmit='return confirm(\"Delete selected item?\")'><input type='hidden' name='path' value='"+
        httpEscape(path)+"'><button>Delete</button></form></td></tr>";
    }
    item.close();item=folder.openNextFile();
  }
  folder.close();
  html+="</tbody></table></div><div class='toolbar' style='margin-top:12px'>";
  if(page>0)html+="<a class='btn' href='/?dir="+httpUrlEncode(dir)+
                   "&page="+String(page-1)+"'>Previous</a>";
  html+="<span class='muted' style='padding:9px'>Page "+String(page+1)+"</span>";
  if(hasMore && page<MAX_PAGE)html+="<a class='btn' href='/?dir="+httpUrlEncode(dir)+
                 "&page="+String(page+1)+"'>Next</a>";
  html+="</div><p class='muted tiny'>"+String(count)+
        " items on this page; 32 per page</p></main></div>";
  html+=R"HTML(<script>
const selected=new URLSearchParams(location.search).get('dir')||'/';
const root=document.getElementById('rootChildren');
const rootToggle=document.getElementById('rootToggle');
const rootLink=document.getElementById('rootLink');
if(selected==='/')rootLink.classList.add('current');
function node(label,path){
 const li=document.createElement('li'),div=document.createElement('div');
 div.className='node';
 const toggle=document.createElement('button');toggle.className='toggle';toggle.type='button';toggle.textContent='▸';
 const icon=document.createElement('span');icon.className='folder';icon.textContent='📁';
 const link=document.createElement('a');link.textContent=label;link.href='/?dir='+encodeURIComponent(path);
 if(path===selected)link.classList.add('current');
 const children=document.createElement('ul');children.hidden=true;
 toggle.onclick=()=>expand(path,children,toggle);
 div.append(toggle,icon,link);li.append(div,children);return {li,children,toggle};
}
async function expand(path,ul,button){
 if(!ul.hidden){ul.hidden=true;button.textContent='▸';return;}
 if(!ul.dataset.loaded){
  button.textContent='…';
  try{
   const response=await fetch('/tree?dir='+encodeURIComponent(path));
   if(!response.ok)throw Error('Cannot load folders');
   const folders=await response.json();
   for(const folder of folders){const item=node(folder.name,folder.path);ul.append(item.li);}
   ul.dataset.loaded='1';
  }catch(e){button.textContent='!';return;}
 }
 ul.hidden=false;button.textContent='▾';
}
(async()=>{
 await expand('/',root,rootToggle);
 let current='',parts=selected.split('/').filter(Boolean);
 for(const part of parts){
   current+='/'+part;
   const link=Array.from(document.querySelectorAll('.tree a')).find(a=>decodeURIComponent(new URL(a.href).searchParams.get('dir')||'/')===current);
   if(!link)break;
   const li=link.closest('li');
   const children=li.querySelector(':scope > ul'),button=li.querySelector(':scope > .node > .toggle');
   if(children&&button)await expand(current,children,button);
 }
})();
</script></body></html>)HTML";
  httpFiles->send(200,"text/html; charset=utf-8",html);
}
static const char* httpInlineType(const String& filename){
  String ext=filename.substring(filename.lastIndexOf('.')+1);
  ext.toLowerCase();
  if(ext=="txt"||ext=="log"||ext=="cfg"||ext=="ini"||ext=="md"||
     ext=="c"||ext=="cpp"||ext=="h"||ext=="hpp"||ext=="py"||ext=="bas"||
     ext=="asm"||ext=="mac"||ext=="lst")return "text/plain; charset=utf-8";
  if(ext=="csv")return "text/csv; charset=utf-8";
  if(ext=="json")return "application/json";
  if(ext=="png")return "image/png";
  if(ext=="jpg"||ext=="jpeg")return "image/jpeg";
  if(ext=="gif")return "image/gif";
  if(ext=="webp")return "image/webp";
  if(ext=="bmp")return "image/bmp";
  if(ext=="ico")return "image/x-icon";
  if(ext=="pdf")return "application/pdf";
  if(ext=="mp3")return "audio/mpeg";
  if(ext=="wav")return "audio/wav";
  if(ext=="ogg")return "audio/ogg";
  if(ext=="mp4")return "video/mp4";
  if(ext=="webm")return "video/webm";
  // HTML, SVG, JavaScript, and unknown files stay downloads rather than executing.
  return nullptr;
}
static void httpDownload(){
  if(!httpAuth())return;
  String path=httpFiles->arg("path");
  if(!httpValidPath(path)||path=="/"){httpFiles->send(400,"text/plain","Invalid path");return;}
  File f=SD.open(path.c_str(),FILE_READ);
  if(!f||f.isDirectory()){if(f)f.close();httpFiles->send(404,"text/plain","File not found");return;}
  String name=path.substring(path.lastIndexOf('/')+1);
  name.replace("\"","_");
  const char* mime=httpInlineType(name);
  const bool inlineView=httpFiles->arg("view")=="1" && mime;
  httpFiles->sendHeader("Content-Disposition",
    String(inlineView?"inline":"attachment")+"; filename=\""+name+"\"");
  httpFiles->streamFile(f,inlineView?mime:"application/octet-stream");
  f.close();
}
static void httpMkdir(){
  if(!httpAuth())return;
  String dir=httpFolderArg(),name=httpFiles->arg("name");
  if(dir.isEmpty()||!httpValidName(name)){httpFiles->send(400,"text/plain","Invalid folder");return;}
  String path=httpChild(dir,name);
  if(!httpValidPath(path)){
    httpFiles->send(400,"text/plain","Destination path too long or invalid");return;
  }
  if(SD.exists(path.c_str())||!SD.mkdir(path.c_str())){httpFiles->send(409,"text/plain","Cannot create folder");return;}
  httpRedirect(dir);
}
static void httpRename(){
  if(!httpAuth())return;
  String oldPath=httpFiles->arg("path"),name=httpFiles->arg("name");
  if(!httpValidPath(oldPath)||oldPath=="/"||!httpValidName(name)){
    httpFiles->send(400,"text/plain","Invalid rename");return;
  }
  int last=oldPath.lastIndexOf('/');
  String parent=last<=0?"/":oldPath.substring(0,last);
  String dest=httpChild(parent,name);
  if(!httpValidPath(dest)){
    httpFiles->send(400,"text/plain","Destination path too long or invalid");return;
  }
  if(!SD.exists(oldPath.c_str())||SD.exists(dest.c_str())||
     !SD.rename(oldPath.c_str(),dest.c_str())){httpFiles->send(409,"text/plain","Rename failed");return;}
  httpRedirect(parent);
}
static void httpDelete(){
  if(!httpAuth())return;
  String path=httpFiles->arg("path");
  if(!httpValidPath(path)||path=="/"){httpFiles->send(400,"text/plain","Invalid path");return;}
  File f=SD.open(path.c_str(),FILE_READ);
  if(!f){httpFiles->send(404,"text/plain","Not found");return;}
  bool directory=f.isDirectory();f.close();
  bool ok=directory?SD.rmdir(path.c_str()):SD.remove(path.c_str());
  if(!ok){httpFiles->send(409,"text/plain","Delete failed (folder must be empty)");return;}
  int last=path.lastIndexOf('/');
  httpRedirect(last<=0?"/":path.substring(0,last));
}
static void httpUploadData(){
  if(httpSessionIndex()<0){httpUploadFailed=true;return;}
  HTTPUpload& upload=httpFiles->upload();
  if(upload.status==UPLOAD_FILE_START){
    httpUploadPath="";
    httpUploadFailed=true;
    String dir=httpFolderArg();
    String name=upload.filename;
    // Reject directory separators rather than trusting multipart filenames.
    if(dir.isEmpty()||!httpValidName(name))return;
    String path=httpChild(dir,name);
    if(!httpValidPath(path))return; // Validate the complete destination.
    if(SD.exists(path.c_str()))return; // No silent overwrites.
    httpUploadPath=path;
    httpUploadFile=SD.open(path.c_str(),FILE_WRITE);
    httpUploadFailed=!httpUploadFile;
  }else if(upload.status==UPLOAD_FILE_WRITE){
    if(!httpUploadFailed && httpUploadFile &&
       httpUploadFile.write(upload.buf,upload.currentSize)!=upload.currentSize)
       httpUploadFailed=true;
  }else if(upload.status==UPLOAD_FILE_END || upload.status==UPLOAD_FILE_ABORTED){
    if(httpUploadFile)httpUploadFile.close();
    if(httpUploadFailed||upload.status==UPLOAD_FILE_ABORTED){
      if(httpUploadPath.length())SD.remove(httpUploadPath.c_str());
      httpUploadFailed=true;
    }
  }
}
static void httpUploadDone(){
  if(!httpAuth())return;
  if(httpUploadFailed){httpFiles->send(409,"text/plain","Upload failed or file exists");return;}
  String dir=httpFolderArg();httpRedirect(dir.length()?dir:"/");
}
static void startHttpFiles(bool forceHotspot){
  if(httpRunning){showMessage("HTTP server already running",Screen::Network);return;}
  if(forceHotspot && connLoggerGuardActive){
    showMessage("Stop Connection Logger\nbefore HTTP hotspot",Screen::Network);
    return;
  }
  // Never expose legacy or unpersisted HTTP credentials to the network.
  if(!httpCredentialsReady){
    showMessage("HTTP locked: "+httpLockReason,Screen::Network);return;
  }
  if(usbActive || (!sdReady && !mountSd())){showMessage("SD unavailable",Screen::Network);return;}
  // WebServer's listen port is fixed at construction, so allocate a fresh
  // instance for each start, before altering Wi-Fi or advertising mDNS.
  httpFiles=new (std::nothrow) WebServer(httpPort);
  if(!httpFiles){showMessage("HTTP server memory error",Screen::Network);return;}
  // Keep the existing router-connected mode. Otherwise create a private Wi-Fi
  // access point for direct phone/computer access to the HTTP file manager.
  if(forceHotspot || WiFi.status()!=WL_CONNECTED){
    WiFi.disconnect(false,false);
    WiFi.mode(WIFI_AP);
    if(!WiFi.softAP(hotspotSsid.c_str(),hotspotPassword.c_str())){
      WiFi.mode(WIFI_STA);
      autoConnectWifi();
      delete httpFiles;httpFiles=nullptr;
      showMessage("Hotspot start failed",Screen::Network);
      return;
    }
    httpHotspotActive=true;
  }else httpHotspotActive=false;
  // Every server launch gets a new six-digit code, different from the
  // previous launch even if the device rebooted in between.
  if(!httpNewSessionCode()){
    if(httpHotspotActive){WiFi.softAPdisconnect(true);WiFi.mode(WIFI_STA);
       httpHotspotActive=false;autoConnectWifi();}
    delete httpFiles;httpFiles=nullptr;
    showMessage("HTTP code generation failed",Screen::Network);return;
  }
  // New PIN-only browser sessions are allocated on successful login.
  for(auto& session:httpSessions){session.token="";session.lastUsed=0;}
  httpMdnsHostname=httpDeviceHostname();
  httpMdnsActive=httpMdnsHostname.length()>0 && MDNS.begin(httpMdnsHostname.c_str());
  if(httpMdnsActive)MDNS.addService("http","tcp",httpPort);
  if(httpFindOpenFolder)httpFindOpenFolder.close();
  httpFindDirs.clear();httpFindLower="";httpFindNext=0;++httpFindToken;
  httpRequests=0;httpUploadFailed=false;httpUploadPath="";
  httpFailedLogins=0;httpFailureWindowAt=0;httpLockedUntil=0;
  // ESP32 WebServer must explicitly collect the Cookie request header.
  const char* sessionHeaders[]={"Cookie"};
  httpFiles->collectHeaders(sessionHeaders,1);
  httpFiles->on("/login",HTTP_GET,httpLoginGet);
  httpFiles->on("/login",HTTP_POST,httpLoginPost);
  httpFiles->on("/logout",HTTP_POST,httpLogout);
  httpFiles->on("/",HTTP_GET,httpPage);
  httpFiles->on("/tree",HTTP_GET,httpTree);
  httpFiles->on("/search",HTTP_GET,httpSearchPage);
  httpFiles->on("/history",HTTP_GET,httpHistoryPage);
  httpFiles->on("/history/files",HTTP_GET,httpHistoryFiles);
  httpFiles->on("/history/csv",HTTP_GET,httpHistoryCsv);
  httpFiles->on("/search-step",HTTP_GET,httpSearchStep);
  httpFiles->on("/download",HTTP_GET,httpDownload);
  httpFiles->on("/mkdir",HTTP_POST,httpMkdir);
  httpFiles->on("/rename",HTTP_POST,httpRename);
  httpFiles->on("/delete",HTTP_POST,httpDelete);
  httpFiles->on("/upload",HTTP_POST,httpUploadDone,httpUploadData);
  httpFiles->onNotFound([](){httpFiles->send(404,"text/plain","Not found");});
  httpFiles->begin();
  httpRunning=true;
  httpQrMode=0;
  screen=Screen::HttpFiles;draw();
}

static void drawNetworkInfo() {
  header("NETWORK INFO");
  if(WiFi.status()!=WL_CONNECTED) {
    line(40,"WiFi is not connected",false,WARN);
  } else {
    line(21,"IP: "+WiFi.localIP().toString());
    line(34,"GW: "+WiFi.gatewayIP().toString());
    line(47,"Mask: "+WiFi.subnetMask().toString());
    line(60,"DNS: "+WiFi.dnsIP().toString());
    line(73,"MAC: "+WiFi.macAddress());
    line(86,"SSID: "+WiFi.SSID().substring(0,28));
    line(99,"RSSI: "+String(WiFi.RSSI())+" dBm");
  }
  footer("Enter/B back G0 home");
}
static void drawNetworkInput() {
  header(netTool==2?"PING HOST":netTool==1?"DNS LOOKUP":netTool==3?"TCP PORT SCAN":"LAN RANGE");
  line(27,netTool==4?"StartIP-EndIP:":netTool==3?"Host (common ports):":"Address or hostname:",false,ACCENT);
  line(51,netTarget.length()>35?netTarget.substring(netTarget.length()-35):netTarget);
  footer("Enter run  Del delete Fn+\x60 cancel");
}
static void drawNetworkResult() {
  header(netTool==2?"PING RESULT":netTool==1?"DNS RESULT":netTool==3?"PORT RESULTS":"LAN RESULTS");
  size_t pos=0, row=0; int y=23;
  while(pos<netOutput.length() && y<=108){
    int end=netOutput.indexOf('\n',pos);
    if(end<0)end=netOutput.length();
    if(row++>=netResultScroll){
      line(y,netOutput.substring(pos,end).substring(0,38));
      y+=14;
    }
    pos=end+1;
  }
  scrollIndicator(resultLineCount(netOutput),7,(int)netResultScroll);
  footer("Arrows scroll B back G0 home");
}
static uint16_t netChecksum(const uint8_t *p,size_t len){
  uint32_t sum=0;
  for(size_t i=0;i+1<len;i+=2)sum+=((uint16_t)p[i]<<8)|p[i+1];
  if(len&1)sum+=(uint16_t)p[len-1]<<8;
  while(sum>>16)sum=(sum&65535)+(sum>>16);
  return (uint16_t)~sum;
}
// Short TCP connect attempts; intended for troubleshooting networks you control.
static bool netResolve(const String& host,IPAddress& address){
  return address.fromString(host) || WiFi.hostByName(host.c_str(),address);
}
static void netPortScan(){
  IPAddress ip;
  if(!netResolve(netTarget,ip)){netOutput="Host resolution failed";return;}
  const uint16_t ports[]={21,22,23,25,53,80,110,139,443,445,3389,8080};
  netOutput=ip.toString()+"\n";
  int opened=0;
  for(uint16_t port:ports){
    WiFiClient client;
    bool ok=client.connect(ip,port,180);
    client.stop();
    if(ok){netOutput+=String(port)+" OPEN\n";++opened;}
    delay(1);
  }
  if(!opened)netOutput+="No listed ports open";
}
static uint32_t netIpNumber(IPAddress ip){
  return ((uint32_t)ip[0]<<24)|((uint32_t)ip[1]<<16)|((uint32_t)ip[2]<<8)|ip[3];
}
static IPAddress netIpAddress(uint32_t value){
  return IPAddress((uint8_t)(value>>24),(uint8_t)(value>>16),(uint8_t)(value>>8),(uint8_t)value);
}
static String netPaddedIp(IPAddress ip){
  char buffer[16];
  snprintf(buffer,sizeof(buffer),"%03u.%03u.%03u.%03u",
    (unsigned)ip[0],(unsigned)ip[1],(unsigned)ip[2],(unsigned)ip[3]);
  return String(buffer);
}
// Poll hardware while scanning. A single TCP probe may take up to 60 ms,
// but users can now interrupt between probes instead of waiting minutes.
// 0 = continue, 1 = G0/home, 2 = B/back, 3 = Wi-Fi lost.
static int scanCancellation(){
  M5Cardputer.update();
  if(M5Cardputer.BtnA.wasPressed()){
    lastInteraction=millis();
    keyClick();
    waitingKeyRelease=true;
    return 1;
  }
  if(M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()){
    const Keys k=M5Cardputer.Keyboard.keysState();
    bool back=k.del;
    for(char c:k.word){
      if(c=='b' || c=='B' || (k.fn && c=='`'))back=true;
    }
    if(back){
      lastInteraction=millis();keyClick();
      return 2;
    }
  }
  if(WiFi.status()!=WL_CONNECTED)return 3;
  return 0;
}
static bool netLanScan(){
  int separator=netTarget.indexOf('-');
  if(separator<0){netOutput="Use startIP-endIP";return true;}
  IPAddress from,to;
  if(!from.fromString(netTarget.substring(0,separator)) ||
     !to.fromString(netTarget.substring(separator+1))){
    netOutput="Invalid IPv4 range";return true;
  }
  uint32_t first=netIpNumber(from),last=netIpNumber(to);
  if(last<first || (uint64_t)last-first+1>256){
    netOutput="Select 1 to 256 addresses";return true;
  }
  netOutput="Active hosts:\n";
  header("LAN SCANNING");
  line(22,"Checking:",false,ACCENT);
  line(52,"Active hosts / open ports:",false,MUTED);
  footer("G0 home   B cancel / results");
  const uint16_t ports[]={21,22,23,53,80,139,443,445,3389,8080};
  int found=0;
  // Also poll *within* the per-host port loop. A full /24 can otherwise
  // block the normal event loop for more than two minutes.
  for(uint32_t number=first;;++number){
    int cancel=scanCancellation();
    if(cancel){
      if(cancel==1){goHome();return false;}
      netOutput+=cancel==2?"Scan cancelled (partial results)\n":
                           "WiFi lost (partial results)\n";
      return true;
    }
    IPAddress ip=netIpAddress(number);
    String openPorts;
    M5Cardputer.Display.fillRect(0,35,240,15,BG);
    line(36,netPaddedIp(ip),false,ACCENT);
    for(uint16_t port:ports){
      cancel=scanCancellation();
      if(cancel){
        if(cancel==1){goHome();return false;}
        netOutput+=cancel==2?"Scan cancelled (partial results)\n":
                             "WiFi lost (partial results)\n";
        return true;
      }
      WiFiClient client;
      bool open=client.connect(ip,port,60);
      client.stop();
      if(open){
        if(openPorts.length())openPorts+=",";
        openPorts+=String(port);
      }
    }
    if(openPorts.length()){
      String hostLine=netPaddedIp(ip)+"  "+openPorts;
      netOutput+=hostLine+"\n";
      ++found;
      const int slot=(found-1)%4;
      if(slot==0)M5Cardputer.Display.fillRect(0,65,240,54,BG);
      line(67+slot*13,hostLine.substring(0,38));
    }
    if(number==last)break;
    delay(1);
  }
  if(!found)netOutput+="None found (TCP only)";
  return true;
}
static void runNetworkQuery(){
  netOutput="";
  if(WiFi.status()!=WL_CONNECTED)netOutput="Connect to WiFi first.";
  else if(netTool==4){if(!netLanScan())return;}
  else if(netTool==3)netPortScan();

  else if(netTarget.isEmpty())netOutput="Enter a host.";
  else{
    IPAddress address;
    bool ok=address.fromString(netTarget);
    if(!ok)ok=WiFi.hostByName(netTarget.c_str(),address);
    if(!ok)netOutput="DNS resolution failed.";
    else if(!netPingMode)netOutput=netTarget+"\n"+address.toString();
    else{
      netOutput=netTarget+"\n"+address.toString()+"\n";
      int fd=socket(AF_INET,SOCK_RAW,IPPROTO_ICMP);
      if(fd<0)netOutput+="ICMP socket unavailable";
      else{
        sockaddr_in destination={};
        destination.sin_family=AF_INET;
        destination.sin_addr.s_addr=(uint32_t)address;
        struct timeval timeout={1,0};
        setsockopt(fd,SOL_SOCKET,SO_RCVTIMEO,&timeout,sizeof(timeout));
        const uint16_t ident=(uint16_t)(millis()&65535);
        for(int seq=1;seq<=3;++seq){
          uint8_t packet[16]={8,0,0,0,(uint8_t)(ident>>8),(uint8_t)ident,0,(uint8_t)seq};
          for(int i=8;i<16;++i)packet[i]=(uint8_t)i;
          uint16_t checksum=netChecksum(packet,sizeof(packet));
          packet[2]=(uint8_t)(checksum>>8);packet[3]=(uint8_t)checksum;
          uint32_t began=millis();
          bool reply=false;
          if(sendto(fd,packet,sizeof(packet),0,(sockaddr*)&destination,sizeof(destination))>=0){
            uint8_t received[128];
            uint32_t deadline=began+1000;
            while((int32_t)(deadline-millis())>0){
              int len=recv(fd,received,sizeof(received),0);
              if(len<=0)break;
              int off=(received[0]>>4)==4 ? (received[0]&15)*4:0;
              if(len>=off+8 && received[off]==0 && received[off+1]==0 &&
                 received[off+4]==packet[4] && received[off+5]==packet[5] &&
                 received[off+6]==0 && received[off+7]==(uint8_t)seq){reply=true;break;}
            }
          }
          netOutput+=String(seq)+": "+(reply?String(millis()-began)+" ms":"timeout")+"\n";
          delay(100);
        }
        close(fd);
      }
    }
  }
  netResultScroll=0;
  screen=Screen::NetResult;draw();
}

static void drawDisk() {
  header("FILES / DISK");
  line(29, "SD card operations", false, ACCENT);
  line(51, "Card details", diskIndex==0);
  line(66, "Format SD card (FAT32)", diskIndex==1);
  footer("Up/Down  Enter  G0 home");
}
static void drawFormatWarn(){
  header("FORMAT SD - WARNING");
  line(27,"ERASE ALL FILES ON SD?",false,WARN);
  line(44,"This cannot be undone.",false,WARN);
  line(62,"FAT32 / 512MB to 128GB",false,MUTED);
  line(81,sdReady?String((uint32_t)(SD.cardSize()/1048576ULL))+" MiB card":"NO SD CARD",false,sdReady?FG:WARN);
  footer("Y continue   N/B cancel");
}
static void drawFormatConfirm(){
  header("CONFIRM SD FORMAT");
  line(25,"FINAL CONFIRMATION",false,WARN);
  line(42,"Type FORMAT then Enter",false,FG);
  line(65,sdFormatText+String("_"),false,ACCENT);
  line(85,"All existing data lost",false,WARN);
  footer("Enter erase   Esc cancel");
}
// Called only after two confirmations, never from USB MSC or HTTP handlers.
// Filesystem writes are deliberately blocked during raw FAT32 formatting.
static bool sdFormatWrite(void*,uint32_t lba,uint8_t* data){
  return SD.writeRAW(data,lba);
}
static void sdFormatProgress(void*,uint32_t written,uint32_t total){
  if(!total)return;
  auto& d=M5Cardputer.Display;
  const uint32_t pct=(uint32_t)(100ULL*written/total);
  d.fillRect(3,64,234,26,BG);
  line(69,String("Writing FAT32: ")+pct+"%",false,ACCENT);
  delay(1); // Feed idle/WDT while formatting large FAT tables.
}
static bool sdVerifyFat32(const M5Fat32::Layout& l){
  uint8_t buf[512];
  if(!SD.readRAW(buf,0) || buf[510]!=0x55 || buf[511]!=0xAA ||
     buf[450]!=0x0C || M5Fat32::get32(buf,454)!=l.start ||
     M5Fat32::get32(buf,458)!=l.partitionSectors)return false;
  if(!SD.readRAW(buf,l.start) || buf[510]!=0x55 || buf[511]!=0xAA ||
     buf[13]!=l.sectorsPerCluster ||
     M5Fat32::get32(buf,36)!=l.fatSectors)return false;
  if(!SD.readRAW(buf,l.start+1) ||
     M5Fat32::get32(buf,0)!=0x41615252UL ||
     M5Fat32::get32(buf,484)!=0x61417272UL)return false;
  for(unsigned n=0;n<2;++n){
    if(!SD.readRAW(buf,l.start+M5Fat32::RESERVED+n*l.fatSectors) ||
       M5Fat32::get32(buf,0)!=0x0FFFFFF8UL ||
       M5Fat32::get32(buf,8)!=0x0FFFFFFFUL)return false;
  }
  return true;
}
static void formatSdCard(){
  sdFormatText="";
  if(!sdReady || usbActive || usbWriting || usbPhysicallyAttached || httpRunning || connLoggerGuardActive){
    showMessage("SD busy or unavailable.\nStop USB/HTTP/logger first.",Screen::Disk);
    return;
  }
  if(batteryIsLow()){
    showMessage("Battery low: charge before\nformatting the SD card.",Screen::Disk);
    return;
  }
  const uint64_t sectorCount=(uint64_t)SD.numSectors();
  M5Fat32::Layout layout{};
  if(SD.sectorSize()!=512 || sectorCount>0xFFFFFFFFULL ||
     !M5Fat32::plan((uint32_t)sectorCount,layout)){
    showMessage("Card unsupported.\nFAT32 needs 512-byte sectors,\n512 MiB to 128 GiB.",Screen::Disk);
    return;
  }
  if(httpFindOpenFolder)httpFindOpenFolder.close();
  httpFindDirs.clear();++httpFindToken;
  entries.clear();cwd="/";selected=scrollPos=0;
  // The native USB transport is idle and never presents media outside USB.
  msc.mediaPresent(false);
  header("FORMATTING SD");
  line(25,"DO NOT REMOVE THE CARD",false,WARN);
  line(43,"Do not switch off power",false,WARN);
  footer("Do not interrupt formatting");
  const bool written=M5Fat32::format(layout,esp_random(),
                              sdFormatWrite,sdFormatProgress,nullptr);
  const bool verified=written && sdVerifyFat32(layout);
  // SD.end closes the previous FAT filesystem state before trying the new one.
  SD.end();sdReady=false;
  if(!verified){
    showMessage("SD FORMAT FAILED.\nCard may need formatting\non a PC. Do not use it.",Screen::Disk);
    return;
  }
  if(!mountSd()){
    showMessage("Format written, but FAT32\nmount failed. Reformat on\na PC before using card.",Screen::Disk);
    return;
  }
  sdCheckAt=millis()+SD_CHECK_INTERVAL;
  diskIndex=0;
  showMessage("SD formatted FAT32.\nAll previous files erased.\nCard mounted OK.",Screen::Disk);
}
static void drawUsb() {
  header("USB STORAGE");
  if (!usbActive) {
    line(28,"SD media not active",false,WARN);
    footer("G0 main menu");
    return;
  }
  uint32_t reads,writes,errors,slowR,slowW,maxR,maxW;
  portENTER_CRITICAL(&mscStatsMux);
  reads=mscReads; writes=mscWrites; errors=mscErrors;
  slowR=mscSlowReads;slowW=mscSlowWrites;
  maxR=mscMaxReadMs;maxW=mscMaxWriteMs;
  portEXIT_CRITICAL(&mscStatsMux);
  // tud_mounted() is true only after a USB host configures the device.
  // tud_connect() merely turns on the device-side pull-up and is not
  // evidence of a physical connection.
  const bool hostMounted=tud_mounted();
  usbLastHostMounted=hostMounted;
  line(22,hostMounted?"USB: HOST CONNECTED":"USB: WAITING FOR HOST",false,ACCENT);
  line(36,String("Reads: ")+String(reads)+"  Writes: "+String(writes));
  line(50,String("Errors: ")+String(errors),false,errors?WARN:FG);
  line(64,String("Slow R/W: ")+String(slowR)+"/"+String(slowW));
  line(78,String("Max R: ")+String(maxR)+"ms");
  line(92,String("Max W: ")+String(maxW)+"ms");
  line(106,usbStopNotice?"USB busy; retry G0":usbEjected?"Ejected":hostMounted?"Eject before G0":"No host - G0 exits",false,hostMounted?WARN:MUTED);
  footer(usbStopNotice?"Wait for writes  G0 retry":(hostMounted&&!usbEjected)?"R refresh   G0 after eject":"R refresh   G0 menu");
}
static void draw();
// Detach first, then wait for USB callbacks AND a quiet interval before
// withdrawing SD media. A busy timeout leaves the card mounted and retries on
// the next G0 press; it never forces an SD.end() over an active transfer.
static bool stopUsb() {
  tud_disconnect();
  usbPhysicallyAttached=false;
  const uint32_t began=millis();
  bool idle=false;
  while((uint32_t)(millis()-began)<1500){
    uint32_t pending,lastDone;
    portENTER_CRITICAL(&mscStatsMux);
    pending=mscInFlight;
    lastDone=mscLastFinishedMs;
    portEXIT_CRITICAL(&mscStatsMux);
    const uint32_t now=millis();
    if(!pending && (uint32_t)(now-began)>=120 &&
       (!lastDone || (uint32_t)(now-lastDone)>=120)){
      idle=true;
      break;
    }
    delay(5);
  }
  if(!idle){
    usbStopNotice=true;
    return false;
  }
  msc.mediaPresent(false);
  usbActive=false;
  usbEjected=false;
  usbLastHostMounted=false;
  usbStopNotice=false;
  SD.end();
  sdReady=false;
  sdCheckAt=millis()+SD_CHECK_INTERVAL;
  return true;
}
static void startUsb() {
  if(connLoggerGuardActive){
    showMessage("Stop Connection Logger\nbefore USB storage",Screen::Home);
    return;
  }
  if (!mountSd()) {screen=Screen::Usb;draw();return;}
  if (SD.sectorSize()!=512 || SD.numSectors()==0) {screen=Screen::Usb;draw();return;}
  if (!usbConfigured || !usbStarted) {screen=Screen::Usb;draw();return;}
  usbSectorCount=SD.numSectors();
  portENTER_CRITICAL(&mscStatsMux);
  mscReads=mscWrites=mscErrors=0;
  mscSlowReads=mscSlowWrites=mscMaxReadMs=mscMaxWriteMs=0;
  portEXIT_CRITICAL(&mscStatsMux);
  usbEjected=false;
  usbStopNotice=false;
  portENTER_CRITICAL(&mscStatsMux);
  mscInFlight=0;mscLastFinishedMs=0;
  portEXIT_CRITICAL(&mscStatsMux);
  // Advertise ready media BEFORE the host can enumerate the drive.
  msc.mediaPresent(true);
  usbActive=true;
  usbLastHostMounted=false;
  tud_connect();
  usbPhysicallyAttached=true;
  screen=Screen::Usb;draw();
}
static void drawInput() {
  header(action==Action::Mkdir?"NEW FOLDER":action==Action::NewText?"NEW TEXT FILE":"RENAME");
  line(32, action==Action::Mkdir?"Folder name:":action==Action::NewText?"File name:":"New name:", false, ACCENT);
  line(54, inputText.length()>33 ? inputText.substring(inputText.length()-33) : inputText);
  footer("Type  Enter OK  Fn+` cancel");
}
static void drawConfirm() {
  header("CONFIRM DELETE");
  line(35, "Delete selected file/empty dir?", false, WARN);
  line(57, basenameOf(selectedPath).substring(0,32));
  footer("Y delete   N cancel   G0 home");
}
static void drawMessage() {
  header("MESSAGE");
  auto& d=M5Cardputer.Display;
  d.drawRoundRect(4,24,232,89,6,0x2308);
  d.drawFastHLine(14,31,30,ACCENT);
  // Wrap long notices rather than losing text past the right edge.
  int y=37,from=0;
  while(from<(int)message.length() && y<=102) {
    int end=message.indexOf('\n',from);
    if(end<0)end=message.length();
    if(end==from){y+=14;from=end+1;continue;}
    for(int at=from;at<end && y<=102;at+=37){
      line(y,message.substring(at,std::min(end,at+37)));
      y+=14;
    }
    from=end+1;
  }
  footer("Enter return  G0 home");
}
static String textBuffer;
static int textTop=0, textCursor=0;
static bool textEdit=false;
static bool textDirty=false;
static bool editorExitToHome=false;
static String textFind;
// A deliberate choice is required before losing modified text.
static void drawEditorExit(){
  header("UNSAVED TEXT");
  line(30,"This file has unsaved edits.",false,WARN);
  line(49,"S  Save and exit",false,FG);
  line(66,"D  Discard edits",false,FG);
  line(83,"B  Return to editor",false,FG);
  footer("Choose S / D / B  (G0 locked)");
}
static bool loadText(){
  File f=SD.open(selectedPath.c_str(),FILE_READ);
  if(!f)return false;
  if(f.size()>8192){f.close();return false;}
  textBuffer="";
  while(f.available()){char c=f.read();if(c!='\r')textBuffer+=c;}
  f.close();textTop=0;textCursor=0;textEdit=false;textDirty=false;
  return true;
}
static void drawViewer(){
  header(textEdit?"TEXT EDITOR":"TEXT VIEWER");
  int cursorLine=0,cursorCol=0;
  if(textEdit)for(int i=0;i<textCursor && i<(int)textBuffer.length();++i){
    if(textBuffer[i]=='\n'){++cursorLine;cursorCol=0;}else ++cursorCol;
  }
  int offset=0,number=0,y=24;
  // Include the final empty line after a trailing newline, so the caret
  // remains visible when Enter is pressed at the end of a file.
  while(offset<=(int)textBuffer.length() && y<=108){
    int next=textBuffer.indexOf('\n',offset);
    if(next<0)next=textBuffer.length();
    String row=textBuffer.substring(offset,next);
    if(number>=textTop){
      const bool here=textEdit && cursorLine==number;
      const int start=(here && cursorCol>=29)?cursorCol-28:0;
      const String prefix=String(number+1)+": ";
      String visible=row.substring(start,start+29);
      line(y,prefix+visible,here);
      if(here){
        auto& d=M5Cardputer.Display;
        // Font0 uses 6px character cells at text size 1.
        int column=cursorCol-start;
        int x=7+(prefix.length()+column)*6;
        if(x>234)x=234;
        d.fillRect(x,y+10,5,2,ACCENT);
      }
      y+=14;
    }
    if(next==(int)textBuffer.length())break;
    offset=next+1;++number;
  }
  // When text shrinks or the viewer scrolls past its end, clear any rows
  // that are no longer present without blanking the header or footer.
  if(uiRefreshInPlace && y<120)
    M5Cardputer.Display.fillRect(3,y-2,234,122-y,BG);
  footer(textEdit?"Fn+arrows move Fn+S save Esc exit":"Up/Down scroll F find E edit B back");
}
static bool saveText(){
  if(!sdReady||usbActive)return false;
  String temporary=selectedPath+".tmp",backup=selectedPath+".bak";
  SD.remove(temporary.c_str());
  File f=SD.open(temporary.c_str(),FILE_WRITE);
  if(!f)return false;
  size_t written=f.print(textBuffer);f.flush();f.close();
  if(written!=textBuffer.length()){SD.remove(temporary.c_str());return false;}
  SD.remove(backup.c_str());
  if(!SD.rename(selectedPath.c_str(),backup.c_str())){SD.remove(temporary.c_str());return false;}
  if(!SD.rename(temporary.c_str(),selectedPath.c_str())){
    SD.rename(backup.c_str(),selectedPath.c_str());return false;
  }
  SD.remove(backup.c_str());textDirty=false;return true;
}
static void drawEditorSearch(){
  header("FIND TEXT");line(30,"Find:",false,ACCENT);line(55,textFind);
  footer("Enter search  Esc cancel");
}
#include "ble_keyboard.h"
#include "ble_explorer.h"
#include "wifi_analyzer.h"
#include "connection_logger.h"

static void draw() {
  switch(screen) {
    case Screen::Home: drawHome(); break;
    case Screen::Files: drawFiles(); break;
    case Screen::Viewer: drawViewer(); break;
    case Screen::EditorSearch: drawEditorSearch(); break;
    case Screen::EditorExit: drawEditorExit(); break;
    case Screen::Disk: drawDisk(); break;
    case Screen::FormatWarn: drawFormatWarn(); break;
    case Screen::FormatConfirm: drawFormatConfirm(); break;
    case Screen::Usb: drawUsb(); break;
    case Screen::Input: drawInput(); break;
    case Screen::Confirm: drawConfirm(); break;
    case Screen::Message: drawMessage(); break;
    case Screen::Wifi: drawScan(true); break;
    case Screen::WifiAnalyzer: drawWifiAnalyzer(); break;
    case Screen::WifiAp: drawWifiAnalyzerAp(); break;
    case Screen::WifiChannels: drawWifiAnalyzerChannels(); break;
    case Screen::WifiSignal: drawWifiAnalyzerSignal(); break;
    case Screen::Network: drawNetworkMenu(); break;
    case Screen::ConnectionLogger: connLogDraw(); break;
    case Screen::HttpFiles: drawHttpFiles(); break;
    case Screen::NetInfo: drawNetworkInfo(); break;
    case Screen::NetInput: drawNetworkInput(); break;
    case Screen::NetResult: drawNetworkResult(); break;
    case Screen::Bluetooth: drawScan(false); break;
    case Screen::BluetoothMenu:
      drawBluetoothMenu();
      if(bleExploreRecoveryNeeded){
        line(88,"GATT timeout - R to restart",false,WARN);
        footer("R restart firmware   G0 home");
      }
      break;
    case Screen::BluetoothKeyboard: drawBluetoothKeyboard(); break;
    case Screen::BleDetails: drawBleDetails(); break;
    case Screen::BleConnecting: drawBleConnecting(); break;
    case Screen::BleServices: drawBleServices(); break;
    case Screen::BleChars: drawBleCharacteristics(); break;
    case Screen::BleChar: drawBleCharacteristic(); break;
    case Screen::Infrared: drawIrMenu(); break;
    case Screen::IrManual: drawIrManual(); break;
    case Screen::IrEdit: drawIrEdit(); break;
    case Screen::IrRemote: drawIrRemote(); break;
    case Screen::IrLibrary: drawIrLibrary(); break;
    case Screen::Status: drawStatus(); break;
    case Screen::About: drawAbout(); break;
    case Screen::AboutQr: drawAboutQr(); break;
    case Screen::Settings: drawSettings(); break;
    case Screen::HttpPortEdit: drawHttpPortEdit(); break;
    case Screen::WifiPassword: drawWifiPassword(); break;
    case Screen::WifiConnecting: drawWifiConnecting(); break;
  }
  drawBatteryAlertOverlay();
}
// Repaint navigation rows and highlights without blanking header/footer.
// Full draws are still used on screen changes and after operations.
static void redrawNavigation(){
  uiRefreshInPlace=true;
  draw();
  uiRefreshInPlace=false;
}
static void goHome() { wifiAnalyzerLeave(); bleExplorerCancelGatt(); if(btKeyboardActive)stopBluetoothKeyboard(); if(httpRunning)stopHttpFiles(); if(screen==Screen::WifiConnecting) wifiPauseAutomaticConnection(); wifiPassword=""; screen=Screen::Home; action=Action::None; draw(); }
static void finishEditorExit(bool discard){
  textEdit=false;
  textDirty=false;
  if(discard)textBuffer="";
  if(editorExitToHome)goHome();
  else {screen=Screen::Files;draw();}
}
static void requestEditorExit(bool home){
  editorExitToHome=home;
  if(!textDirty){finishEditorExit(false);return;}
  screen=Screen::EditorExit;
  draw();
}
static void openFiles() { if (!sdReady) mountSd(); cwd="/"; scanDir(); screen=Screen::Files; draw(); }
static void showMessage(const String& s, Screen back=Screen::Files) {
  message=s; returnScreen=back; screen=Screen::Message; draw();
}
static bool hasInvalidName(const String& s) {
  if (!s.length() || s=="." || s==".." || s.length()>100) return true;
  for (auto c:s) if (c=='/' || c=='\\' || c==':' || c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|') return true;
  return false;
}
static void completeInput() {
  if (hasInvalidName(inputText)) { showMessage("Invalid name."); return; }
  bool ok=false;
  String to=childPath(inputText);
  if (SD.exists(to)) { showMessage("Name already exists."); return; }
  if (action==Action::Mkdir) ok=SD.mkdir(to.c_str());
  if (action==Action::NewText) {
    File file=SD.open(to.c_str(),FILE_WRITE);
    if(file){file.close();ok=true;}
  }
  if (action==Action::Rename) ok=SD.rename(selectedPath.c_str(),to.c_str());
  action=Action::None; scanDir(); screen=Screen::Files; draw();
  if (!ok) showMessage("SD operation failed.");
}
static void activateFile() {
  if (selected>=entries.size()) return;
  const auto& e=entries[selected];
  selectedPath=childPath(e.name);
  if (e.dir) { cwd=selectedPath; scanDir(); draw(); }
  else {if(!loadText()){showMessage("File too large or unreadable",Screen::Files);return;}screen=Screen::Viewer;draw();}
}
static void backFile() {
  if (cwd=="/") {goHome();return;}
  int slash=cwd.lastIndexOf('/'); cwd = slash<=0 ? "/" : cwd.substring(0,slash);
  scanDir(); draw();
}
static bool typed(const Keys& k, char c) {
  for (char v:k.word) if (v==c || v==char(c-32)) return true;
  return false;
}
static void handleKeys(const Keys& k) {
  // Fn+S is the global sound toggle except while actively editing text,
  // where it retains its existing save-file behaviour.
  if(k.fn && typed(k,'s') && !(screen==Screen::Viewer && textEdit)){
    keyBeepEnabled=!keyBeepEnabled;
    const bool saved=saveKeyBeep();
    keyClick();  // Turning sound on immediately demonstrates the mode.
    draw();
    auto& d=M5Cardputer.Display;
    d.fillRect(0,120,240,15,0x0205);
    d.setTextColor(saved?ACCENT:WARN,0x0205);
    d.drawString(String("KEY BEEPS: ")+(keyBeepEnabled?"ON":"OFF")+
      (saved?"":" (NOT SAVED)"),4,123);
    keyBeepNoticeAt=millis();
    return;
  }
  keyClick();
  // The Cardputer's printed arrow keys are ; , . / on the base layer.
  // Allow them without Fn for navigation, while retaining WASD as alternatives.
  // In the text editor, reserve unmodified keys for typing (including WASD
  // and punctuation), so cursor movement there still requires Fn+arrows.
  const bool inTextEditor=(screen==Screen::Viewer && textEdit);
  const bool up=(k.fn && typed(k,';')) || (!k.fn && !inTextEditor && (typed(k,';') || typed(k,'w')));
  const bool down=(k.fn && typed(k,'.')) || (!k.fn && !inTextEditor && (typed(k,'.') || typed(k,'s')));
  const bool left=(k.fn && typed(k,',')) || (!k.fn && !inTextEditor && (typed(k,',') || typed(k,'a')));
  const bool right=(k.fn && typed(k,'/')) || (!k.fn && !inTextEditor && (typed(k,'/') || typed(k,'d')));
  const bool escape=k.fn && typed(k,'`');
  const bool backspace=k.del && !k.fn;
  if(screen==Screen::Home) {
    if(left && homeIndex > 0) --homeIndex;
    if(right && homeIndex < 8) ++homeIndex;
    if(k.enter) {
      // Explicit dispatch for all nine launcher tiles.
      switch (homeIndex) {
        case 0: openFiles(); break;
        case 1: startUsb(); break;
        case 2: scanWifi(); break;
        case 3:
          screen=Screen::Network;netMenuIndex=0;draw();
          break;
        case 4: screen=Screen::BluetoothMenu;bluetoothMenuIndex=0;draw();break;
        case 5:
          screen = Screen::Infrared;
          draw();
          break;
        case 6: screen=Screen::Settings;settingsIndex=0;drawSettings();break;
        case 7:
          screen = Screen::Status;
          statusScroll=0;
          drawStatus();
          break;
        case 8: screen=Screen::About;aboutScroll=0;drawAbout();break;
      }
      return;
    }
  } else if(screen==Screen::BluetoothMenu){
    if(bleExploreRecoveryNeeded && typed(k,'r')){ESP.restart();return;}
    if(escape||backspace||typed(k,'b')){goHome();return;}
    if(up && bluetoothMenuIndex>0)--bluetoothMenuIndex;
    if(down && bluetoothMenuIndex<1)++bluetoothMenuIndex;
    if(k.enter){
      // Do not use the BLE radio while the background GATT worker is active.
      if(bleExploreTaskActive.load()){
        showMessage(bleExploreRecoveryNeeded?
          "GATT timeout. Press R in Bluetooth menu to restart firmware":
          "GATT discovery finishing",Screen::BluetoothMenu);return;
      }
      if(bluetoothMenuIndex==0)scanBluetooth();
      else startBluetoothKeyboard();
      return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::BleDetails){
    if(bleExploreRecoveryNeeded && typed(k,'r')){ESP.restart();return;}
    if(escape||backspace||typed(k,'b')){screen=Screen::Bluetooth;draw();return;}
    if(up && bleExploreDetailScroll>0)--bleExploreDetailScroll;
    if(down){
      const int total=(int)bleExplorerAdvertLines().size()+(!bleExploreNotice.isEmpty()?1:0);
      if(bleExploreDetailScroll<std::max(0,total-7))++bleExploreDetailScroll;
    }
    if(k.enter){
      if(bleExploreTaskActive.load()){
        bleExploreNotice="Discovery still running";draw();return;
      }
      bleExplorerStartGatt();return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::BleConnecting){
    if(bleExploreRecoveryNeeded && typed(k,'r')){ESP.restart();return;}
    if(escape||backspace||typed(k,'b')){
      bleExplorerCancelGatt();bleExploreNotice="Cancelling discovery...";
      screen=Screen::BleDetails;draw();return;
    }
    return;
  } else if(screen==Screen::BleServices){
    if(escape||backspace||typed(k,'b')){screen=Screen::BleDetails;draw();return;}
    if(up && bleExploreServiceSelected>0)--bleExploreServiceSelected;
    if(down && bleExploreServiceSelected+1<bleExploreServices.size())++bleExploreServiceSelected;
    if(bleExploreServiceSelected<(size_t)bleExploreServiceScroll)
      bleExploreServiceScroll=(int)bleExploreServiceSelected;
    if(bleExploreServiceSelected>=(size_t)(bleExploreServiceScroll+6))
      bleExploreServiceScroll=(int)bleExploreServiceSelected-5;
    if(k.enter && bleExploreServiceSelected<bleExploreServices.size()){
      bleExploreCharSelected=0;bleExploreCharScroll=0;
      screen=Screen::BleChars;draw();return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::BleChars){
    if(escape||backspace||typed(k,'b')){screen=Screen::BleServices;draw();return;}
    if(bleExploreServiceSelected>=bleExploreServices.size())return;
    const auto& chars=bleExploreServices[bleExploreServiceSelected].chars;
    if(up && bleExploreCharSelected>0)--bleExploreCharSelected;
    if(down && bleExploreCharSelected+1<chars.size())++bleExploreCharSelected;
    if(bleExploreCharSelected<(size_t)bleExploreCharScroll)
      bleExploreCharScroll=(int)bleExploreCharSelected;
    if(bleExploreCharSelected>=(size_t)(bleExploreCharScroll+6))
      bleExploreCharScroll=(int)bleExploreCharSelected-5;
    if(k.enter && bleExploreCharSelected<chars.size()){
      screen=Screen::BleChar;draw();return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::BleChar){
    if(escape||backspace||typed(k,'b')||k.enter){screen=Screen::BleChars;draw();}
    return;
  } else if(screen==Screen::BluetoothKeyboard){
    // HID mode consumes keys directly in loop; only G0 is local.
    return;
  } else if(screen==Screen::EditorExit) {
    // A second G0 press must NOT bypass the unsaved-changes choice.
    if(typed(k,'b') || escape || backspace || k.enter){
      screen=Screen::Viewer;draw();return;
    }
    if(typed(k,'s')){
      if(saveText()){finishEditorExit(false);}
      else showMessage("Save failed; edits retained",Screen::Viewer);
      return;
    }
    if(typed(k,'d')){finishEditorExit(true);return;}
    return;
  } else if(screen==Screen::Settings) {
    if(escape||backspace||typed(k,'b')){goHome();return;}
    if(up && settingsIndex>0)--settingsIndex;
    if(down && settingsIndex<9)++settingsIndex;
    if(left)settingsActivate(-1);
    else if(right || k.enter)settingsActivate(1);
    else if(up||down)redrawNavigation();
    else drawSettings();
    return;
  } else if(screen==Screen::HttpPortEdit) {
    if(escape){screen=Screen::Settings;draw();return;}
    if(k.enter){
      if(!configNumber(httpPortInput,1,65535)){
        showMessage("Port must be 1-65535",Screen::HttpPortEdit);return;
      }
      const uint16_t selectedPort=(uint16_t)httpPortInput.toInt();
      if(selectedPort!=httpPort &&
         !configApply(configWithValue(activeConfig,"HTTPD","PORT",String(selectedPort)))){
        showMessage("Port save failed: "+configError,Screen::HttpPortEdit);return;
      }
      httpPort=selectedPort;
      screen=Screen::Settings;
      showMessage("HTTP port saved: "+String(httpPort),Screen::Settings);
      return;
    }
    if(k.del){if(httpPortInput.length())httpPortInput.remove(httpPortInput.length()-1);}
    else if(!k.fn)for(char c:k.word)
      if(c>='0'&&c<='9'&&httpPortInput.length()<5)httpPortInput+=c;
    draw();return;
  } else if(screen==Screen::About) {
    if(escape||backspace||typed(k,'b')){goHome();return;}
    if(typed(k,'q')||k.enter){screen=Screen::AboutQr;draw();return;}
    if(up && aboutScroll>0)--aboutScroll;
    if(down && aboutScroll<15)++aboutScroll;
    redrawNavigation();return;
  } else if(screen==Screen::AboutQr) {
    if(escape||backspace||typed(k,'b')||typed(k,'q')||k.enter){
      screen=Screen::About;draw();return;
    }
    return;
  } else if(screen==Screen::Network) {
    if(escape||backspace||typed(k,'b')){goHome();return;}
    if(up && netMenuIndex>0)--netMenuIndex;
    if(down && netMenuIndex<7)++netMenuIndex;
    if(k.enter){
      if(netMenuIndex==0){screen=Screen::NetInfo;draw();return;}
      if(netMenuIndex==7){screen=Screen::ConnectionLogger;draw();return;}
      if(netMenuIndex==5||netMenuIndex==6){startHttpFiles(netMenuIndex==6);return;}
      if(WiFi.status()!=WL_CONNECTED){
        showMessage("Connect to WiFi first",Screen::Network);return;
      }
      netTool=netMenuIndex;
      netPingMode=(netTool==2);
      if(netTool==4){
        IPAddress ip=WiFi.localIP(),mask=WiFi.subnetMask();
        uint32_t base=netIpNumber(ip)&netIpNumber(mask);
        uint32_t broadcast=base|(~netIpNumber(mask));
        uint32_t first=base+1,last=broadcast>base+1?broadcast-1:base+1;
        if((uint64_t)last-first+1>256)last=first+255;
        netTarget=netIpAddress(first).toString()+"-"+netIpAddress(last).toString();
      } else netTarget=netTool==2?netDefaultTarget:netTool==3?WiFi.gatewayIP().toString():"";

      screen=Screen::NetInput;draw();return;
    }
  } else if(screen==Screen::ConnectionLogger){
    if(escape||backspace||typed(k,'b')){screen=Screen::Network;draw();return;}
    if(k.enter){
      if(connectionLoggerRunning())connLogStop();
      else connLogStart();
      connLoggerGuardActive=connectionLoggerRunning();
      if(screen==Screen::ConnectionLogger)draw();
      return;
    }
    if(typed(k,'r')){draw();return;}
    return;
  } else if(screen==Screen::HttpFiles){
    if(escape||backspace||typed(k,'b')){stopHttpFiles();screen=Screen::Network;draw();return;}
    if(typed(k,'q')||k.enter){
      if(httpHotspotActive)httpQrMode=(httpQrMode+1)%3;
      else httpQrMode=httpQrMode==0?2:0;
      drawHttpFiles();return;
    }
    if(typed(k,'r'))drawHttpFiles();
    return;
  } else if(screen==Screen::NetInfo) {
    if(escape||backspace||typed(k,'b')||k.enter){screen=Screen::Network;draw();return;}
  } else if(screen==Screen::NetInput) {
    if(escape){screen=Screen::Network;draw();return;}
    if(k.enter){
      runNetworkQuery();return;
    }
    if(k.del){if(netTarget.length())netTarget.remove(netTarget.length()-1);}
    else if(!k.fn) for(char c:k.word)
      if(c>=33 && c<=126 && netTarget.length()<63)netTarget+=c;
  } else if(screen==Screen::NetResult) {
    if(escape||backspace||typed(k,'b')||k.enter){screen=Screen::Network;draw();return;}
    if(up && netResultScroll>0)--netResultScroll;
    if(down && netResultScroll<(size_t)std::max(0,resultLineCount(netOutput)-7))
      ++netResultScroll;
  } else if(screen==Screen::Infrared) {
    if(escape||backspace||typed(k,'b')) {goHome();return;}
    if(up && irMenuIndex>0)--irMenuIndex;
    if(down && irMenuIndex<3)++irMenuIndex;
    if(k.enter){
      if(irMenuIndex==0){screen=Screen::IrManual;irNotice="";draw();return;}
      if(irMenuIndex==1){screen=Screen::IrRemote;irRemoteSelection=0;draw();return;}
      if(irMenuIndex==2){
        screen=Screen::IrLibrary;
        irLibrarySelection=0;
        for(size_t i=0;i<irProfiles.size();i++)
          if(irProfiles[i].slot==irActiveSlot)irLibrarySelection=(int)i;
        irLibraryScroll=std::max(0,irLibrarySelection-5);
        draw();return;
      }
      showMessage("IR TX: GPIO44\\nNEC / Samsung\\nLibrary in NVS\\nImport via Settings",Screen::Infrared);return;
    }
  } else if(screen==Screen::IrLibrary) {
    if(escape||backspace||typed(k,'b')){screen=Screen::Infrared;draw();return;}
    if(up&&irLibrarySelection>0)--irLibrarySelection;
    if(down&&irLibrarySelection+1<(int)irProfiles.size())++irLibrarySelection;
    if(irLibrarySelection<irLibraryScroll)irLibraryScroll=irLibrarySelection;
    if(irLibrarySelection>=irLibraryScroll+6)irLibraryScroll=irLibrarySelection-5;
    if(k.enter){
      if(irProfiles.empty()){showMessage("No saved remotes",Screen::IrLibrary);return;}
      if(!irSelectProfile((size_t)irLibrarySelection)){
        showMessage("Failed saving selection",Screen::IrLibrary);return;
      }
      screen=Screen::IrRemote;irRemoteSelection=0;draw();return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::IrManual) {
    if(escape||backspace||typed(k,'b')){screen=Screen::Infrared;draw();return;}
    if(typed(k,'a')||typed(k,'c')){
      irEditField=typed(k,'a')?0:1;
      irEditText=irEditField==0?String(irAddress,HEX):String(irCommand,HEX);
      screen=Screen::IrEdit;draw();return;
    }
    if(k.enter){irSend(irAddress,irCommand);draw();return;}
  } else if(screen==Screen::IrEdit) {
    if(escape){screen=Screen::IrManual;draw();return;}
    if(k.enter) {
      uint32_t value=0;
      if(parseHexValue(irEditText,value,irEditField==0?65535:255)){
        if(irEditField==0)irAddress=(uint16_t)value;else irCommand=(uint8_t)value;
        irNotice="Value updated";screen=Screen::IrManual;draw();return;
      }
      irNotice="Invalid hex";screen=Screen::IrManual;draw();return;
    }
    if(k.del && irEditText.length())irEditText.remove(irEditText.length()-1);
    else if(!k.fn)for(char c:k.word)if(irEditText.length()<6 && ((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')))irEditText+=c;
  } else if(screen==Screen::IrRemote) {
    if(escape||backspace||typed(k,'b')){screen=Screen::Infrared;draw();return;}
    if(typed(k,'l')){
      screen=Screen::IrLibrary;
      irLibrarySelection=0;
      for(size_t i=0;i<irProfiles.size();i++)
        if(irProfiles[i].slot==irActiveSlot)irLibrarySelection=(int)i;
      irLibraryScroll=std::max(0,irLibrarySelection-5);
      draw();return;
    }
    if(up && irRemoteSelection>0)--irRemoteSelection;
    if(down && irRemoteSelection<5)++irRemoteSelection;
    if(k.enter){
      if(irProfileLoaded && irButtonPresent[irRemoteSelection])
        irSend(irProfileAddress,irButtonCommands[irRemoteSelection],irProfileSamsung);
      else irNotice="No remote / code unset";
      draw();return;
    }
  } else if(screen==Screen::WifiPassword) {
    if (escape) {wifiPassword="";screen=Screen::Wifi;draw();return;}
    if (k.enter) {beginWifiConnection();return;}
    if (k.del) {if(wifiPassword.length()) wifiPassword.remove(wifiPassword.length()-1);}
    else for(char c:k.word) if(c>=32 && c<=126 && wifiPassword.length()<63) wifiPassword+=c;
    redrawNavigation();return;
  } else if(screen==Screen::WifiConnecting) {
    // The connection attempt is asynchronous; G0 is handled centrally.
    return;
  } else if(screen==Screen::Wifi || screen==Screen::Bluetooth) {
    if (escape||backspace||typed(k,'b')) {
      if(screen==Screen::Bluetooth){screen=Screen::BluetoothMenu;draw();}
      else goHome();
      return;
    }
    if (screen==Screen::Wifi && typed(k,'a')) {wifiAnalyzerOpen();return;}
    if (screen==Screen::Wifi && typed(k,'p')) {saveWifiConfig();return;}
    if (screen==Screen::Wifi && typed(k,'l')) {loadWifiConfig();return;}
    if (screen==Screen::Wifi && typed(k,'d')) {
      WiFi.setAutoReconnect(false);
      WiFi.disconnect(false,false);
      wifiAutoAttemptActive=false;
      wifiAutoNextAt=millis()+WIFI_AUTO_RETRY_MS;
      wifiPassword="";
      scanStatus="Disconnected";
      draw();return;
    }
    if (typed(k,'r')) {if(screen==Screen::Wifi) scanWifi(); else scanBluetooth();return;}
    if (screen==Screen::Bluetooth && k.enter &&
        scanSelection<bleExploreAdvertisements.size()) {
      bleExploreSelected=scanSelection;bleExploreDetailScroll=0;bleExploreNotice="";
      screen=Screen::BleDetails;draw();return;
    }
    // E explicitly edits the password when a saved credential has changed.
    // The normal Enter action below uses saved credentials automatically.
    if (screen==Screen::Wifi && typed(k,'e') && scanSelection<scanEntries.size()) {
      const auto& network=scanEntries[scanSelection];
      if(network.label=="<hidden>"){scanStatus="Hidden SSID unsupported";draw();return;}
      if(!network.secured){scanStatus="Open network - no password";draw();return;}
      wifiTarget=network.label;
      wifiPassword="";
      screen=Screen::WifiPassword;draw();return;
    }
    if (screen==Screen::Wifi && k.enter && scanSelection<scanEntries.size()) {
      const auto& network=scanEntries[scanSelection];
      if (network.label=="<hidden>") {scanStatus="Hidden SSID unsupported";draw();return;}
      wifiTarget=network.label;
      wifiPassword="";
      // Selecting a previously saved network connects directly, without
      // another password prompt. Unsaved secured networks still prompt.
      if (network.secured) {
        if(savedWifiPasswordFor(wifiTarget,wifiPassword)){
          beginWifiConnection();return;
        }
        screen=Screen::WifiPassword;draw();return;
      }
      beginWifiConnection();return;
    }
    if (up && scanSelection>0) --scanSelection;
    if (down && scanSelection+1<scanEntries.size()) ++scanSelection;
    if (scanSelection<scanScroll) scanScroll=scanSelection;
    if (scanSelection>=scanScroll+6) scanScroll=scanSelection-5;
  } else if(screen==Screen::WifiAnalyzer){
    if(escape||backspace||typed(k,'b')){wifiAnalyzerLeave();screen=Screen::Wifi;draw();return;}
    if(typed(k,'r')){wifiAnalyzerScan();return;}
    if(typed(k,'c')){screen=Screen::WifiChannels;draw();return;}
    if(up && wifiAnalyzerSelected>0)--wifiAnalyzerSelected;
    if(down && wifiAnalyzerSelected+1<wifiAnalyzerAps.size())++wifiAnalyzerSelected;
    if(wifiAnalyzerSelected<wifiAnalyzerScroll)wifiAnalyzerScroll=wifiAnalyzerSelected;
    if(wifiAnalyzerSelected>=wifiAnalyzerScroll+6)wifiAnalyzerScroll=wifiAnalyzerSelected-5;
    if(k.enter && wifiAnalyzerSelected<wifiAnalyzerAps.size()){
      screen=Screen::WifiAp;draw();return;
    }
    redrawNavigation();return;
  } else if(screen==Screen::WifiAp){
    if(escape||backspace||typed(k,'b')){screen=Screen::WifiAnalyzer;draw();return;}
    if(typed(k,'s') && wifiAnalyzerSelected<wifiAnalyzerAps.size()){
      wifiAnalyzerStartSignal();return;
    }
    if(typed(k,'r')){wifiAnalyzerScan();return;}
    return;
  } else if(screen==Screen::WifiChannels){
    if(escape||backspace||typed(k,'b')){screen=Screen::WifiAnalyzer;draw();return;}
    if(typed(k,'r')){wifiAnalyzerScan();return;}
    return;
  } else if(screen==Screen::WifiSignal){
    if(escape||backspace||typed(k,'b')){wifiAnalyzerStopSignal();screen=Screen::WifiAp;draw();return;}
    return;
  } else if(screen==Screen::Usb) {
    if (typed(k,'r')) {drawUsb();return;}
    return;
  } else if(screen==Screen::Status) {
    if(escape||backspace||typed(k,'b')) {goHome();return;}
    if(typed(k,'r')) {drawStatus();return;}
    if(up && statusScroll>0)--statusScroll;
    if(down && statusScroll<10)++statusScroll;
    redrawNavigation();return;
  } else if(screen==Screen::Files) {
    if (up && selected>0) --selected;
    if (down && selected+1<entries.size()) ++selected;
    if(selected<scrollPos) scrollPos=selected;
    if(selected>=scrollPos+6) scrollPos=selected-5;
    if(k.enter) {activateFile();return;}
    if(escape||backspace||typed(k,'b')) {backFile();return;}
    if(typed(k,'r')) { if (!sdReady) mountSd(); else probeSd(); scanDir(); }
    if(typed(k,'m')) {diskIndex=0;screen=Screen::Disk;draw();return;}
    if(typed(k,'n') && sdReady) {action=Action::Mkdir;inputText="";screen=Screen::Input;draw();return;}
    if(typed(k,'t') && sdReady) {action=Action::NewText;inputText="";screen=Screen::Input;draw();return;}
    if(typed(k,'e') && selected<entries.size()) {action=Action::Rename;selectedPath=childPath(entries[selected].name);inputText=entries[selected].name;screen=Screen::Input;draw();return;}
    if(typed(k,'x') && selected<entries.size()) {action=Action::Delete;selectedPath=childPath(entries[selected].name);screen=Screen::Confirm;draw();return;}
  } else if(screen==Screen::Viewer) {
    if(escape || (k.fn && typed(k,'b'))){
      requestEditorExit(false);return;
    }
    if(k.fn && typed(k,'s') && textEdit){showMessage(saveText()?"Saved":"Save failed",Screen::Viewer);return;}
    if(!textEdit && typed(k,'e')){textEdit=true;textCursor=0;draw();return;}
    if(!textEdit && typed(k,'f')){textFind="";screen=Screen::EditorSearch;draw();return;}
    if(textEdit){
      if(left && textCursor>0)--textCursor;
      else if(right && textCursor<(int)textBuffer.length())++textCursor;
      else if(up || down){
        int lineStart=textBuffer.lastIndexOf('\n',textCursor-1)+1;
        int column=textCursor-lineStart;
        if(up && lineStart>0){
          int previousEnd=lineStart-1;
          int previousStart=textBuffer.lastIndexOf('\n',previousEnd-1)+1;
          textCursor=previousStart+std::min(column,previousEnd-previousStart);
        }else if(down){
          int next=textBuffer.indexOf('\n',textCursor);
          if(next>=0){
            int nextStart=next+1;
            int nextEnd=textBuffer.indexOf('\n',nextStart);
            if(nextEnd<0)nextEnd=textBuffer.length();
            textCursor=nextStart+std::min(column,nextEnd-nextStart);
          }
        }
      }else if(k.del && textCursor>0){textBuffer.remove(--textCursor,1);textDirty=true;}
      else if(k.enter && textBuffer.length()<8192){
        textBuffer=textBuffer.substring(0,textCursor)+"\n"+textBuffer.substring(textCursor);
        ++textCursor;textDirty=true;
      }else if(!k.fn)for(char c:k.word)if(c>=32&&c<=126&&textBuffer.length()<8192){
        textBuffer=textBuffer.substring(0,textCursor)+String(c)+textBuffer.substring(textCursor);
        ++textCursor;textDirty=true;
      }
      int cursorLine=0;
      for(int i=0;i<textCursor;++i)if(textBuffer[i]=='\n')++cursorLine;
      if(cursorLine<textTop)textTop=cursorLine;
      if(cursorLine>=textTop+6)textTop=cursorLine-5;
    } else {
      if(up && textTop>0)--textTop;
      if(down && textTop<1000)++textTop;
    }
    redrawNavigation();return;
  } else if(screen==Screen::EditorSearch) {
    if(escape){screen=Screen::Viewer;draw();return;}
    if(k.enter){
      int pos=textBuffer.indexOf(textFind);
      if(pos>=0 && textFind.length()){
        textTop=0;
        for(int i=0;i<pos;++i)if(textBuffer[i]=='\n')++textTop;
      }
      screen=Screen::Viewer;draw();return;
    }
    if(k.del&&textFind.length())textFind.remove(textFind.length()-1);
    else if(!k.fn)for(char c:k.word)if(c>=32&&c<=126&&textFind.length()<40)textFind+=c;
    draw();return;
  } else if(screen==Screen::Disk) {
    if(up||down) diskIndex=1-diskIndex;
    if(k.enter) {
      if(diskIndex==0) {
        if(!sdReady) showMessage("No mounted SD card.",Screen::Disk);
        else showMessage("Capacity: "+String((uint32_t)(SD.cardSize()/1048576))+" MiB\nUsed: "+String((uint32_t)(SD.usedBytes()/1048576))+" MiB",Screen::Disk);
      } else {
        if(!sdReady)showMessage("No mounted SD card.",Screen::Disk);
        else {screen=Screen::FormatWarn;draw();}
      }
      return;
    }
    if(escape||backspace) {screen=Screen::Files;draw();return;}
  } else if(screen==Screen::FormatWarn) {
    if(typed(k,'y')){sdFormatText="";screen=Screen::FormatConfirm;draw();return;}
    if(typed(k,'n')||typed(k,'b')||escape||backspace){screen=Screen::Disk;draw();return;}
    return;
  } else if(screen==Screen::FormatConfirm) {
    if(escape || (k.fn&&typed(k,'b'))){sdFormatText="";screen=Screen::Disk;draw();return;}
    if(k.enter){
      if(sdFormatText=="FORMAT")formatSdCard();
      else showMessage("Type FORMAT exactly\nto confirm SD erasure.",Screen::FormatConfirm);
      return;
    }
    if(k.del){if(sdFormatText.length())sdFormatText.remove(sdFormatText.length()-1);}
    else if(!k.fn)for(char c:k.word){
      if(sdFormatText.length()>=6)break;
      if(c>='a'&&c<='z')c=(char)(c-'a'+'A');
      if(c>='A'&&c<='Z')sdFormatText+=c;
    }
    draw();return;
  } else if(screen==Screen::Input) {
    if(escape) {action=Action::None;screen=Screen::Files;draw();return;}
    if(k.enter) {completeInput();return;}
    if(k.del) {if(inputText.length()) inputText.remove(inputText.length()-1);}
    else if(!k.fn) for(char c:k.word) if(c>=32 && c<=126 && inputText.length()<100) inputText+=c;
  } else if(screen==Screen::Confirm) {
    if(typed(k,'y')) {
      bool ok=false;
      File f=SD.open(selectedPath.c_str()); bool isDir=f && f.isDirectory(); if(f)f.close();
      ok=isDir ? SD.rmdir(selectedPath.c_str()) : SD.remove(selectedPath.c_str());
      scanDir();screen=Screen::Files;draw();
      if(!ok) showMessage("Delete failed.\nDirectory must be empty.");
      return;
    }
    if(typed(k,'n')||escape||backspace) {screen=Screen::Files;draw();return;}
  } else if(screen==Screen::Message) {
    if(k.enter||escape||backspace) {screen=returnScreen;draw();return;}
  }
  // Lightweight repaint for navigation only. Input/editing and screen
  // transitions keep their normal full render for correctness.
  const bool navigation=(up||down||left||right) && (
     screen==Screen::Home || screen==Screen::Files ||
     screen==Screen::Wifi || screen==Screen::WifiAnalyzer ||
     screen==Screen::Bluetooth ||
     screen==Screen::BluetoothMenu || screen==Screen::BleDetails ||
     screen==Screen::BleServices || screen==Screen::BleChars ||
     screen==Screen::Network || screen==Screen::NetResult ||
     screen==Screen::Infrared || screen==Screen::IrRemote ||
     screen==Screen::Disk);
  const bool textInput=(screen==Screen::Input || screen==Screen::NetInput ||
                        screen==Screen::IrEdit || screen==Screen::EditorSearch);
  if(navigation || textInput)redrawNavigation();
  else draw();
}
void setup() {
  auto cfg=M5.config();
  M5Cardputer.begin(cfg,true);
  M5Cardputer.Speaker.setVolume(36);  // Low-volume key click; no startup sound.
  M5Cardputer.Display.setRotation(1);
  M5Cardputer.Display.setFont(&fonts::Font0);
  M5Cardputer.Display.setTextSize(1);
  const uint32_t splashStarted=millis();
  drawStartupSplash();
  Serial.begin(115200);
  IrSender.begin(DISABLE_LED_FEEDBACK);
  IrSender.setSendPin(IR_TX_PIN);
  sdReady=mountSd();
  Preferences nvsProbe;nvsReady=nvsProbe.begin("m5knife",false);if(nvsReady)nvsProbe.end();
  if(!configLoadNvs(activeConfig)){
    if(!sdReady||!configImportSd()){
      configApply("[SETTINGS]\nAUTO_WIFI=1\nNTP=1\nBRIGHTNESS=128\nSLEEP_MIN=0\nTZ_HOURS=0\n[WIFI]\n[REMOTE]\n[HTTPD]\n");
    }
  }
  readSettings();hardenCredentials();irLoadLibrary();applySettings();autoConnectWifi();
  lastInteraction=millis();
  sdCheckAt=millis()+SD_CHECK_INTERVAL;
  USB.onEvent(usbEvent);
  // Register MSC and begin native USB at boot so an already-connected
  // Windows PC can enumerate the device. Present media only in USB mode.
  msc.vendorID("M5STACK");
  msc.productID("CARDPUTER SD");
  msc.productRevision("1.0");
  msc.onRead(mscRead);
  msc.onWrite(mscWrite);
  msc.onStartStop(mscStartStop);
  msc.mediaPresent(false);
  const uint32_t sectors = sdReady ? SD.numSectors() : 0;
  // Report a large enough logical unit; actual limits enforced in callbacks.
  usbSectorCount = sectors;
  usbConfigured = msc.begin(sectors ? sectors : 1048576, 512);
  if (usbConfigured) {
    usbStarted = USB.begin();
    if (usbStarted) {
      // Keep the device electrically detached until the SD card is
      // ready and the user explicitly enters USB mode.
      tud_disconnect();
      usbPhysicallyAttached=false;
    }
  }
  // The image remains visible while the SD/NVS/USB setup runs, and for at
  // least two seconds in total. It never needs the SD card to be present.
  const uint32_t splashElapsed=(uint32_t)(millis()-splashStarted);
  if(splashElapsed<2000)delay(2000-splashElapsed);
  draw();
}
void loop() {
  M5Cardputer.update();
  const uint32_t batteryNow=millis();
  if((int32_t)(batteryNow-batteryNextSample)>=0){
    batteryNextSample=batteryNow+BATTERY_SAMPLE_MS;
    const int pct=(int)M5.Power.getBatteryLevel();
    const int millivolts=(int)M5.Power.getBatteryVoltage();
    // Zero/invalid voltage indicates unavailable battery telemetry, not 0%.
    if(pct>=0 && pct<=100 && millivolts>=2000 && millivolts<=5000){
      const bool previouslyLow=batteryIsLow();
      batteryReportedPercent=pct;
      if(pct>=BATTERY_REARM_THRESHOLD)batteryAlertLatched=false;
      if(pct<=BATTERY_LOW_THRESHOLD && !batteryAlertLatched){
        batteryAlertLatched=true;
        batteryAlertUntil=batteryNow+BATTERY_POPUP_MS;
        // Wake a sleeping screen long enough for the warning to be visible.
        lastInteraction=batteryNow;
        M5Cardputer.Display.setBrightness(brightness);
        // Non-modal notice: no Screen change, input capture or forced shutdown.
        draw();
      }else if(previouslyLow!=batteryIsLow()){
        // Update the persistent low-battery footer when the threshold changes.
        draw();
      }
    }
  }
  if(batteryAlertUntil && !batteryPopupActive()){
    batteryAlertUntil=0;
    draw();  // Remove the timed notice, leave LOW n% in the footer.
  }
  bleExplorerTick(); // GATT worker completes without blocking G0 or the UI
  wifiAnalyzerTick(); // asynchronous scan / graph, no blocking scan calls
  wifiAutomaticTick(); // Non-blocking saved-network attempts with timeouts.
  startNtp();
  connLogTick(); // Background connectivity samples; SD writes remain on main task.
  if(httpRunning){
    const wifi_mode_t mode=WiFi.getMode();
    const bool connectionLost=httpHotspotActive?
      (mode!=WIFI_AP && mode!=WIFI_AP_STA):
      WiFi.status()!=WL_CONNECTED;
    if(connectionLost){stopHttpFiles();showMessage("HTTP server stopped: WiFi lost",Screen::Home);}
    else httpFiles->handleClient();
  }
  if(sleepMinutes>0 && (uint32_t)(millis()-lastInteraction)>(uint32_t)sleepMinutes*60000UL)
    M5Cardputer.Display.setBrightness(0);
  // G0 is globally handled BEFORE all tool-specific keyboard processing.
  // Refresh USB host status only when enumeration changes, not every frame.
  if(screen==Screen::Usb && usbActive && tud_mounted()!=usbLastHostMounted)
    drawUsb();
  if(M5Cardputer.BtnA.wasPressed()) {
    keyClick();
    if (usbActive) {
      if ((!tud_mounted() || usbEjected || usbStopNotice) && !usbWriting) {
        if(stopUsb())goHome();
        else drawUsb();
      }else drawUsb();
    } else if(screen==Screen::EditorExit){
      // Keep the confirmation visible until Save, Discard or Back.
      draw();
    } else if((screen==Screen::Viewer ||
                (screen==Screen::Message && returnScreen==Screen::Viewer)) && textDirty){
      requestEditorExit(true);
    } else goHome();
    lastInteraction=millis();applySettings();waitingKeyRelease=true;
  }
  if(M5Cardputer.BtnA.wasReleased()) waitingKeyRelease=false;
  if(waitingKeyRelease) {delay(5);return;}
  if(screen==Screen::BluetoothKeyboard){
    // Poll the full held-key state every loop, not isChange(): M5Cardputer
    // 1.1.1's isChange() checks only the NUMBER of held keys.
    bluetoothKeyboardTick();
  }else if(M5Cardputer.Keyboard.isChange() && M5Cardputer.Keyboard.isPressed()){
    lastInteraction=millis();applySettings();
    handleKeys(M5Cardputer.Keyboard.keysState());
  }
  // Restore only the footer after a sound-mode toast, not the whole display.
  if(keyBeepNoticeAt && (uint32_t)(millis()-keyBeepNoticeAt)>=1400){
    keyBeepNoticeAt=0;
    if(screen==Screen::AboutQr || (screen==Screen::HttpFiles && httpQrMode!=0))
      draw(); // QR screens render their own lower labels rather than a footer.
    else footer(uiLastFooter);
  }
  if(screen==Screen::WifiConnecting) {
    wl_status_t state=WiFi.status();
    if(state==WL_CONNECTED) showWifiConnectionResult(true);
    else if((uint32_t)(millis()-wifiConnectStarted)>=WIFI_CONNECT_TIMEOUT_MS) {
      WiFi.disconnect(false,false);
      showWifiConnectionResult(false);
    }
  }
  // Preserve finished/partial LAN scan results if Wi-Fi goes away.
  // Only an active network input screen requires an immediate connection.
  if(screen==Screen::NetInput && WiFi.status()!=WL_CONNECTED) {
    showMessage("WiFi disconnected",Screen::Home);
  }
  // Probe while navigating as well as on Home, without touching USB-owned
  // media or checking the filesystem in the middle of an HTTP upload.
  if(!usbActive && (int32_t)(millis()-sdCheckAt)>=0){
    sdCheckAt=millis()+SD_CHECK_INTERVAL;
    if(!httpUploadFile){
      const bool was=sdReady;
      probeSd();
      if(was!=sdReady){
        if(screen==Screen::Files){
          if(sdReady)scanDir();
          else {entries.clear();selected=scrollPos=0;fileScanError="SD removed";}
        }
        if(!sdReady && httpRunning){
          stopHttpFiles();
          showMessage("SD removed: HTTP server stopped",Screen::Home);
        }else if(screen==Screen::Home || screen==Screen::Files ||
                 screen==Screen::Disk || screen==Screen::Status ||
                 screen==Screen::ConnectionLogger){
          draw(); // Refresh the SD indicator and any visible file list.
        }
      }
    }
  }
  delay(10);
}
