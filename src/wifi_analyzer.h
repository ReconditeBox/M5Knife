// M5Knife v0.8.5-dev: local, 2.4 GHz-only Wi-Fi analyser.
// Read-only: no Wi-Fi authentication/connection changes, no packet injection.
// Relies on the Arduino-ESP32 2.0.16 asynchronous scan API.
#pragma once
#include <esp_wifi.h>

struct WifiAnalyzerAP {
  String name;
  String bssid;
  int32_t rssi=0;
  int32_t channel=0;
  wifi_auth_mode_t auth=WIFI_AUTH_OPEN;
};

static std::vector<WifiAnalyzerAP> wifiAnalyzerAps;
static size_t wifiAnalyzerSelected=0, wifiAnalyzerScroll=0;
static bool wifiAnalyzerEnabled=false;
static bool wifiAnalyzerScanning=false, wifiAnalyzerMonitorScan=false;
static String wifiAnalyzerMessage;
static int wifiAnalyzerScores[14]={};
static int wifiAnalyzerRecommended=0;
static uint32_t wifiAnalyzerScanBegan=0, wifiAnalyzerLastProbe=0, wifiAnalyzerLastSample=0;
static String wifiAnalyzerSignalBssid, wifiAnalyzerSignalName;
static int wifiAnalyzerSignalHistory[46]={};
static size_t wifiAnalyzerSignalCount=0;
static int wifiAnalyzerLastRSSI=-127;

static const char* wifiAnalyzerSecurity(wifi_auth_mode_t mode){
  switch(mode){
    case WIFI_AUTH_OPEN: return "Open";
    case WIFI_AUTH_WEP: return "WEP";
    case WIFI_AUTH_WPA_PSK: return "WPA-Personal";
    case WIFI_AUTH_WPA2_PSK: return "WPA2-Personal";
    case WIFI_AUTH_WPA_WPA2_PSK: return "WPA/WPA2";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "WPA2-Enterprise";
    case WIFI_AUTH_WPA3_PSK: return "WPA3-Personal";
    case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA2/WPA3";
    default: return "Other/unknown";
  }
}
static const char* wifiAnalyzerStrength(int rssi){
  if(rssi>=-55)return "Excellent";
  if(rssi>=-67)return "Good";
  if(rssi>=-75)return "Fair";
  return "Weak";
}
static bool wifiAnalyzerIsConnectedTarget(){
  return WiFi.status()==WL_CONNECTED &&
         wifiAnalyzerSignalBssid.equalsIgnoreCase(WiFi.BSSIDstr());
}
static void wifiAnalyzerAppendSample(int rssi){
  if(wifiAnalyzerSignalCount<46){
    wifiAnalyzerSignalHistory[wifiAnalyzerSignalCount++]=rssi;
  }else{
    for(size_t i=1;i<46;++i)wifiAnalyzerSignalHistory[i-1]=wifiAnalyzerSignalHistory[i];
    wifiAnalyzerSignalHistory[45]=rssi;
  }
  wifiAnalyzerLastRSSI=rssi;
  wifiAnalyzerLastSample=millis();
}
static void wifiAnalyzerComputeChannels(){
  for(int channel=0;channel<14;++channel)wifiAnalyzerScores[channel]=0;
  for(const auto& ap:wifiAnalyzerAps){
    if(ap.channel<1 || ap.channel>13)continue;
    // Approximate 20 MHz neighbouring-channel overlap, weighted by RSSI.
    // These scores are *not* measurements of packet traffic/utilisation.
    const int strength=constrain((int)(ap.rssi+100),5,65);
    for(int channel=1;channel<=13;++channel){
      const int delta=abs(channel-ap.channel);
      if(delta<5)wifiAnalyzerScores[channel]+=(5-delta)*strength;
    }
  }
  wifiAnalyzerRecommended=0;
  if(wifiAnalyzerAps.empty())return;
  const int choices[]={1,6,11};
  for(int channel:choices){
    if(!wifiAnalyzerRecommended ||
       wifiAnalyzerScores[channel]<wifiAnalyzerScores[wifiAnalyzerRecommended])
      wifiAnalyzerRecommended=channel;
  }
}
static void wifiAnalyzerCancelScan(){
  if(wifiAnalyzerScanning){
    // This analyser owns the only asynchronous Wi-Fi scan it starts.
    esp_wifi_scan_stop();
    WiFi.scanDelete();
    wifiAnalyzerScanning=false;
  }
}
static void wifiAnalyzerLeave(){
  wifiAnalyzerEnabled=false;
  wifiAnalyzerCancelScan();
  wifiAnalyzerSignalCount=0;
  wifiAnalyzerSignalBssid="";
  wifiAnalyzerSignalName="";
  wifiAnalyzerAps.clear();
}
static void wifiAnalyzerScan(bool monitor=false){
  if(!wifiAnalyzerEnabled || wifiAnalyzerScanning)return;
  wifiAnalyzerMonitorScan=monitor;
  if(!monitor)wifiAnalyzerMessage="Scanning (async)...";
  // Preserve a connected station, like the existing Wi-Fi scanner does.
  if(!(WiFi.getMode() & WIFI_MODE_STA))WiFi.mode(WIFI_STA);
  WiFi.scanDelete();
  const int16_t result=WiFi.scanNetworks(true,true);
  if(result==WIFI_SCAN_FAILED){
    wifiAnalyzerMessage="Scan could not start";
    wifiAnalyzerScanning=false;
  }else{
    wifiAnalyzerScanning=true;
    wifiAnalyzerScanBegan=millis();
  }
  if(!monitor)draw();
}
static void wifiAnalyzerOpen(){
  wifiAnalyzerEnabled=true;
  wifiAnalyzerSelected=wifiAnalyzerScroll=0;
  wifiAnalyzerAps.clear();
  wifiAnalyzerSignalCount=0;
  wifiAnalyzerMessage="Starting scan...";
  screen=Screen::WifiAnalyzer;
  wifiAnalyzerScan();
}
static void wifiAnalyzerStartSignal(){
  if(wifiAnalyzerSelected>=wifiAnalyzerAps.size())return;
  wifiAnalyzerCancelScan();
  const WifiAnalyzerAP& target=wifiAnalyzerAps[wifiAnalyzerSelected];
  wifiAnalyzerSignalBssid=target.bssid;
  wifiAnalyzerSignalName=target.name;
  wifiAnalyzerSignalCount=0;
  wifiAnalyzerLastRSSI=-127;
  wifiAnalyzerLastProbe=millis()-5000;
  wifiAnalyzerLastSample=millis()-1100;
  screen=Screen::WifiSignal;
  draw();
}
static void wifiAnalyzerStopSignal(){
  wifiAnalyzerCancelScan();
  wifiAnalyzerSignalCount=0;
}
static void drawWifiAnalyzerSignal();
// Update only the graph and two reading rows for the live signal display.
// The static header/footer remain in place, avoiding a full-screen flash.
static void wifiAnalyzerRedrawSignal(){
  if(screen!=Screen::WifiSignal)return;
  uiRefreshInPlace=true;
  drawWifiAnalyzerSignal();
  uiRefreshInPlace=false;
}
static void wifiAnalyzerTick(){
  if(!wifiAnalyzerEnabled)return;
  const uint32_t now=millis();
  if(wifiAnalyzerScanning){
    const int16_t count=WiFi.scanComplete();
    if(count==WIFI_SCAN_RUNNING){
      // A stuck or interrupted scan must not leave the analyser unusable.
      if((uint32_t)(now-wifiAnalyzerScanBegan)>17000){
        wifiAnalyzerCancelScan();
        wifiAnalyzerMessage="Scan timed out: R retry";
        if(screen==Screen::WifiSignal)wifiAnalyzerRedrawSignal();
        else draw();
      }
      return;
    }
    wifiAnalyzerScanning=false;
    if(count<0){
      WiFi.scanDelete();
      wifiAnalyzerMessage="Scan failed: R retry";
      if(screen!=Screen::WifiSignal)draw();
      return;
    }
    if(wifiAnalyzerMonitorScan && screen==Screen::WifiSignal){
      int value=-127;
      for(int i=0;i<count;++i){
        if(WiFi.BSSIDstr(i).equalsIgnoreCase(wifiAnalyzerSignalBssid)){
          value=WiFi.RSSI(i);break;
        }
      }
      wifiAnalyzerAppendSample(value);
      WiFi.scanDelete();
      wifiAnalyzerRedrawSignal();
      return;
    }
    const String prior=(wifiAnalyzerSelected<wifiAnalyzerAps.size())?
      wifiAnalyzerAps[wifiAnalyzerSelected].bssid:String();
    std::vector<WifiAnalyzerAP> found;
    for(int i=0;i<count && i<96;++i){
      WifiAnalyzerAP ap;
      ap.name=WiFi.SSID(i);
      if(ap.name.isEmpty())ap.name="<hidden>";
      ap.bssid=WiFi.BSSIDstr(i);
      ap.rssi=WiFi.RSSI(i);
      ap.channel=WiFi.channel(i);
      ap.auth=WiFi.encryptionType(i);
      found.push_back(ap);
    }
    WiFi.scanDelete();
    std::sort(found.begin(),found.end(),[](const WifiAnalyzerAP& a,const WifiAnalyzerAP& b){
      return a.rssi>b.rssi;
    });
    wifiAnalyzerAps.swap(found);
    if(wifiAnalyzerAps.empty())wifiAnalyzerSelected=wifiAnalyzerScroll=0;
    else{
      wifiAnalyzerSelected=std::min(wifiAnalyzerSelected,wifiAnalyzerAps.size()-1);
      for(size_t i=0;i<wifiAnalyzerAps.size();++i)
        if(!prior.isEmpty() && wifiAnalyzerAps[i].bssid.equalsIgnoreCase(prior)){
          wifiAnalyzerSelected=i;break;
        }
      if(wifiAnalyzerSelected<wifiAnalyzerScroll)wifiAnalyzerScroll=wifiAnalyzerSelected;
      if(wifiAnalyzerSelected>=wifiAnalyzerScroll+6)wifiAnalyzerScroll=wifiAnalyzerSelected-5;
    }
    wifiAnalyzerComputeChannels();
    wifiAnalyzerMessage=String(count)+" APs seen (2.4 GHz)";
    draw();
    return;
  }
  if(screen==Screen::WifiSignal){
    if(wifiAnalyzerIsConnectedTarget()){
      if((uint32_t)(now-wifiAnalyzerLastSample)>=1000){
        wifiAnalyzerAppendSample(WiFi.RSSI());
        wifiAnalyzerRedrawSignal();
      }
    }else if((uint32_t)(now-wifiAnalyzerLastProbe)>=5000){
      wifiAnalyzerLastProbe=now;
      wifiAnalyzerScan(true);
    }
  }
}
static void drawWifiAnalyzer(){
  header("WIFI ANALYSER");
  line(21,wifiAnalyzerScanning?"Scanning...":wifiAnalyzerMessage,false,ACCENT);
  if(wifiAnalyzerAps.empty())line(65,"No access points yet",false,MUTED);
  for(int row=0;row<6;++row){
    const size_t n=wifiAnalyzerScroll+row;
    if(n>=wifiAnalyzerAps.size())break;
    const WifiAnalyzerAP& ap=wifiAnalyzerAps[n];
    String label=ap.name;
    if(label.length()>19)label=label.substring(0,16)+"...";
    label+=" "+String(ap.channel)+"/"+String(ap.rssi);
    line(37+row*13,label,n==wifiAnalyzerSelected);
  }
  scrollIndicator((int)wifiAnalyzerAps.size(),6,(int)wifiAnalyzerScroll,35,80);
  footer("Enter details C channels R scan B back");
}
static void drawWifiAnalyzerAp(){
  header("ACCESS POINT");
  if(wifiAnalyzerSelected>=wifiAnalyzerAps.size()){
    line(55,"No AP selected",false,WARN);
    footer("B back");return;
  }
  const WifiAnalyzerAP& ap=wifiAnalyzerAps[wifiAnalyzerSelected];
  line(21,"SSID: "+ap.name.substring(0,31),false,ACCENT);
  line(35,"BSSID: "+ap.bssid);
  line(49,"Channel: "+String(ap.channel)+" (2.4 GHz)");
  line(63,"Security: "+String(wifiAnalyzerSecurity(ap.auth)).substring(0,27));
  line(77,"Signal: "+String(ap.rssi)+" dBm ("+wifiAnalyzerStrength(ap.rssi)+")");
  line(92,"Frequency: "+String(ap.channel>=1 && ap.channel<=13?2407+5*ap.channel:0)+" MHz");
  footer("S signal graph R rescan B back");
}
static void drawWifiAnalyzerChannels(){
  header("WIFI CHANNELS");
  if(wifiAnalyzerScanning)line(20,"Refreshing channel scores...",false,ACCENT);
  else line(20,wifiAnalyzerRecommended?"Best of 1/6/11: CH "+String(wifiAnalyzerRecommended):"No channel data",false,ACCENT);
  auto& d=M5Cardputer.Display;
  const int x0=11, dx=17, baseY=106, maxHeight=62;
  int largest=1;
  for(int channel=1;channel<=13;++channel)
    largest=std::max(largest,wifiAnalyzerScores[channel]);
  for(int channel=1;channel<=13;++channel){
    const int x=x0+(channel-1)*dx;
    const int height=(wifiAnalyzerScores[channel]*maxHeight)/largest;
    const uint16_t colour=(channel==wifiAnalyzerRecommended)?ACCENT:
      (wifiAnalyzerScores[channel]>largest*2/3?WARN:0x7A69);
    if(height>0)d.fillRect(x,baseY-height,10,height,colour);
    d.setTextColor(channel==wifiAnalyzerRecommended?ACCENT:FG,BG);
    d.drawCenterString(String(channel),x+5,109);
  }
  footer("Approx overlap/RSSI R scan B back");
}
static void drawWifiAnalyzerSignal(){
  header("WIFI SIGNAL");
  if(uiRefreshInPlace)M5Cardputer.Display.fillRect(0,51,240,68,BG);
  line(21,wifiAnalyzerSignalName.substring(0,30),false,ACCENT);
  const String reading=wifiAnalyzerLastRSSI==-127?"Not detected":
    String(wifiAnalyzerLastRSSI)+" dBm  "+wifiAnalyzerStrength(wifiAnalyzerLastRSSI);
  line(35,reading+String(wifiAnalyzerIsConnectedTarget()?" [linked]":" [scan]"));
  auto& d=M5Cardputer.Display;
  constexpr int x0=22,x1=235,yTop=53,yBottom=110;
  d.drawFastHLine(x0,yBottom,x1-x0,MUTED);
  d.drawFastHLine(x0,83,x1-x0,0x3186);
  d.setTextColor(MUTED,BG);
  d.drawString("-40",2,52);d.drawString("-70",2,80);d.drawString("-95",2,104);
  const int width=wifiAnalyzerSignalCount>1?
    (x1-x0)/(int)(wifiAnalyzerSignalCount-1):4;
  int oldX=0,oldY=0;bool oldValid=false;
  for(size_t i=0;i<wifiAnalyzerSignalCount;++i){
    const int value=wifiAnalyzerSignalHistory[i];
    const int x=x0+(int)i*width;
    const bool valid=value>=-100 && value<=-15;
    if(valid){
      const int clamped=constrain(value,-95,-40);
      const int y=yBottom-((clamped+95)*(yBottom-yTop))/55;
      if(oldValid)d.drawLine(oldX,oldY,x,y,ACCENT);
      else d.fillCircle(x,y,1,ACCENT);
      oldX=x;oldY=y;
    }
    oldValid=valid;
  }
  footer("Linked 1s / nearby ~5s B back");
}
