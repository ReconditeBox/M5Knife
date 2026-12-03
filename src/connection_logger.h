#pragma once
// M5Knife connection logger. Included once by main.cpp after the display and
// SD helpers have been declared. The worker NEVER accesses SD or the display.
#include <atomic>
#include <vector>
#include <WiFiClient.h>
#include <esp_timer.h>
#include <sys/time.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

// Each monitoring session gets its own CSV; the name reflects its UTC start
// time when NTP is available, rather than overwriting a previous session.
static String connLogFilePath;
static bool connLogFileNeedsUtcName=false;
static uint64_t connLogStartedUptime=0;
// Keep the established three-second public internet reachability probes.
// Wi-Fi link transitions are now captured asynchronously as ESP32 events.
static constexpr uint32_t CONN_LOG_INTERVAL_MS=3000UL;
static constexpr uint32_t CONN_LOG_HEARTBEAT_MS=3600000UL;
static constexpr size_t CONN_LOG_MAX_BUFFER=32;

struct ConnLogSample {
  uint32_t session;
  uint64_t uptimeMs;
  time_t utc;
  uint16_t utcMs;
  int16_t rssi;
  uint8_t kind;       // 0 = TCP probe, 1 = Wi-Fi driver event
  uint8_t wifi;       // associated and has an IPv4 address
  uint8_t internet;   // reachable public TCP endpoint (probes only)
};

static std::atomic<bool> connLogActive{false};
static std::atomic<uint32_t> connLogSession{0};
static QueueHandle_t connLogQueue=nullptr;
static TaskHandle_t connLogWorkerHandle=nullptr;
static bool connLogCallbacksRegistered=false; // installed just once; queue persists
static std::atomic<uint32_t> connLogQueueDrops{0};
static int8_t connLogWifi=-1,connLogInternet=-1;
static bool connLogHadClock=false;
static String connLogSsid,connLogLastEvent,connLogError;
static uint32_t connLogSamples=0,connLogEvents=0,connLogDropped=0;
static uint32_t connLogHeartbeatAt=0,connLogRetryAt=0,connLogNextFlushAt=0;
static uint32_t connLogLastDrawAt=0;
static std::vector<String> connLogPending;

static bool connectionLoggerRunning(){return connLogActive.load();}
static uint64_t connLogUptimeMs(){return (uint64_t)esp_timer_get_time()/1000ULL;}
static uint64_t connLogUptime(){return connLogUptimeMs()/1000ULL;}
static void connLogReadUtc(time_t &utc,uint16_t &millisPart){
  struct timeval now{};
  gettimeofday(&now,nullptr);
  utc=now.tv_sec;
  millisPart=(uint16_t)(now.tv_usec/1000);
}
static bool connLogClockValid(time_t t){return t>=1672531200;} // 2023-01-01
static String connLogTimestamp(time_t t,uint16_t millisPart=0){
  if(!connLogClockValid(t))return "UNSYNCED";
  struct tm utc{};
  if(!gmtime_r(&t,&utc))return "UNSYNCED";
  char stamp[32];
  if(!strftime(stamp,sizeof(stamp),"%Y-%m-%dT%H:%M:%S",&utc))return "UNSYNCED";
  char precise[40];
  snprintf(precise,sizeof(precise),"%s.%03uZ",stamp,(unsigned)millisPart);
  return String(precise);
}
static String connLogUptimeText(uint64_t secs){
  char buf[28];snprintf(buf,sizeof(buf),"%llu",(unsigned long long)secs);
  return String(buf);
}
// Finds a fresh filename without touching any existing logs. UTC filenames
// use the session start instant; a clockless start uses uptime temporarily.
// The numeric suffix prevents collisions even across very rapid restarts.
static bool connLogUniquePath(time_t utc,uint64_t uptime,String &path){
  String base;
  if(connLogClockValid(utc)){
    struct tm dt{};
    char stamp[24];
    if(!gmtime_r(&utc,&dt) ||
       !strftime(stamp,sizeof(stamp),"%Y%m%d_%H%M%S",&dt))return false;
    base=String("/CONNECT_")+stamp+"_UTC";
  }else{
    base=String("/CONNECT_UPTIME_")+connLogUptimeText(uptime);
  }
  for(unsigned i=0;i<1000;++i){
    String candidate=base;
    if(i){char suffix[8];snprintf(suffix,sizeof(suffix),"_%03u",i);candidate+=suffix;}
    candidate+=".CSV";
    if(!SD.exists(candidate.c_str())){path=candidate;return true;}
  }
  return false;
}
static String connLogUptimePrecise(uint64_t uptimeMs){
  char fraction[6];
  snprintf(fraction,sizeof(fraction),".%03u",(unsigned)(uptimeMs%1000ULL));
  return connLogUptimeText(uptimeMs/1000ULL)+fraction;
}
static String connLogCsvSsid(){
  String s=connLogSsid;
  s.replace("\"","\"\"");s.replace("\r"," ");s.replace("\n"," ");
  return "\""+s+"\"";
}
static String connLogState(int8_t value){
  return value<0?"UNKNOWN":value?"UP":"DOWN";
}
static void connLogRecord(const char* event,uint64_t uptimeMs,time_t utc,int rssi,
                          uint16_t utcMs=0){
  String row=connLogTimestamp(utc,utcMs)+","+connLogUptimePrecise(uptimeMs)+","+
    event+","+connLogState(connLogWifi)+","+connLogState(connLogInternet)+","+
    connLogCsvSsid()+","+(connLogWifi==1?String(rssi):String(""))+"\n";
  if(connLogPending.size()>=CONN_LOG_MAX_BUFFER){
    connLogPending.erase(connLogPending.begin());++connLogDropped;
  }
  connLogPending.push_back(row);
  ++connLogEvents;
  connLogLastEvent=String(event)+" "+connLogTimestamp(utc,utcMs);
}
// A successful append is closed immediately: no persistent file descriptors,
// minimal data loss if power fails, and safe SD removal after each write.
static bool connLogFlush(){
  if(connLogPending.empty())return true;
  if(!sdReady || usbActive){connLogError="SD missing - buffering";return false;}
  if(!connLogFilePath.length()){
    connLogError="No log filename selected";return false;
  }
  bool fresh=!SD.exists(connLogFilePath.c_str());
  if(!fresh){
    File previous=SD.open(connLogFilePath.c_str(),FILE_READ);
    if(previous){fresh=previous.size()==0;previous.close();}
  }
  File f=SD.open(connLogFilePath.c_str(),FILE_APPEND);
  if(!f){connLogError="Cannot open log CSV";return false;}
  bool ok=true;
  static constexpr const char* CSV_HEADER=
    "utc_time,uptime_seconds,event,wifi,internet,ssid,rssi_dbm\n";
  if(fresh){
    const size_t bytes=strlen(CSV_HEADER);
    if(f.write((const uint8_t*)CSV_HEADER,bytes)!=bytes)ok=false;
  }
  size_t saved=0;
  if(ok){
    for(const auto& row:connLogPending){
      if(f.write((const uint8_t*)row.c_str(),row.length())!=row.length()){
        ok=false;break;
      }
      ++saved;
    }
  }
  f.flush();f.close();
  if(saved)connLogPending.erase(connLogPending.begin(),connLogPending.begin()+saved);
  connLogError=ok?String(""):String("SD write failed - buffering");
  return ok;
}

// Wi-Fi event callbacks run in the separate Arduino event task. Never call
// WiFi, SD, WebServer, display or String operations from this callback.
// Copy small timestamped events into the SAME FIFO as TCP probe results so a
// disconnect/reconnect pair is not lost between three-second samples.
static void connLogWifiEvent(WiFiEvent_t event,WiFiEventInfo_t info){
  (void)info;
  if(!connLogActive.load())return;
  bool up=false;
  switch(event){
    case ARDUINO_EVENT_WIFI_STA_GOT_IP: up=true;break;
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
    case ARDUINO_EVENT_WIFI_STA_STOP: break;
    default:return;
  }
  ConnLogSample item{};
  item.session=connLogSession.load();
  item.kind=1;
  item.wifi=up?1:0;
  item.uptimeMs=connLogUptimeMs();
  connLogReadUtc(item.utc,item.utcMs);
  if(connLogQueue && xQueueSend(connLogQueue,&item,0)!=pdTRUE)
    ++connLogQueueDrops;
}

// Separate FreeRTOS task: two bounded TCP probes do not freeze the Cardputer
// UI, Bluetooth HID, G0 handling, or the HTTP file server. The second address
// is a fallback to avoid marking an entire ISP as down for one endpoint failure.
static void connLogWorkerTask(void*){
  for(;;){
    if(!connLogActive.load()){
      vTaskDelay(pdMS_TO_TICKS(250));continue;
    }
    const uint32_t session=connLogSession.load();
    const uint32_t checkStarted=millis();
    ConnLogSample sample{};
    sample.session=session;
    sample.kind=0;
    const bool wifiAtStart=WiFi.status()==WL_CONNECTED &&
      WiFi.localIP()!=IPAddress(0,0,0,0);
    sample.internet=0;
    if(wifiAtStart){
      WiFiClient client;
      bool reachable=client.connect(IPAddress(1,1,1,1),443,1200);
      client.stop();
      if(!reachable && connLogActive.load() && connLogSession.load()==session){
        reachable=client.connect(IPAddress(8,8,8,8),853,1200);
        client.stop();
      }
      sample.internet=reachable?1:0;
    }
    // A disconnect may occur while the bounded TCP calls are underway.
    // Sample the link *again* before posting, so a stale pre-disconnect
    // snapshot cannot undo an event delivered during a probe.
    sample.wifi=WiFi.status()==WL_CONNECTED &&
      WiFi.localIP()!=IPAddress(0,0,0,0);
    if(!sample.wifi || !wifiAtStart)sample.internet=0;
    sample.rssi=sample.wifi?(int16_t)WiFi.RSSI():0;
    sample.uptimeMs=connLogUptimeMs();
    connLogReadUtc(sample.utc,sample.utcMs);
    if(connLogActive.load() && connLogSession.load()==session && connLogQueue)
      xQueueSend(connLogQueue,&sample,0);
    while(connLogActive.load() && connLogSession.load()==session &&
          (uint32_t)(millis()-checkStarted)<CONN_LOG_INTERVAL_MS)
      vTaskDelay(pdMS_TO_TICKS(150));
  }
}

static void connLogDraw(){
  header("CONN LOGGER");
  const bool active=connectionLoggerRunning();
  line(23,String("Status: ")+(active?"RUNNING":"STOPPED"),false,active?ACCENT:WARN);
  line(36,"WiFi: "+connLogState(connLogWifi),false,
       connLogWifi==1?ACCENT:WARN);
  line(49,"Internet: "+connLogState(connLogInternet),false,
       connLogInternet==1?ACCENT:WARN);
  line(62,connLogFilePath.length()?connLogFilePath.substring(1):
       String("CSV: not started"),false,MUTED);
  line(75,"Checks: "+String(connLogSamples)+"  Events: "+String(connLogEvents));
  if(!sdReady)line(88,"SD NOT MOUNTED",false,WARN);
  else if(connLogPending.empty())line(88,"Saved to SD",false,ACCENT);
  else line(88,"Buffered: "+String(connLogPending.size())+
            "  Dropped: "+String(connLogDropped),false,WARN);
  if(connLogError.length())line(101,connLogError,false,WARN);
  else if(connLogLastEvent.length())line(101,connLogLastEvent,false,MUTED);
  else line(101,"WiFi events + 3s internet checks",false,MUTED);
  footer("Enter start/stop  B back  G0 home");
}

static bool connLogStart(){
  if(connectionLoggerRunning())return true;
  if(usbActive || usbWriting){
    showMessage("Stop USB storage first",Screen::ConnectionLogger);return false;
  }
  if(!sdReady && !mountSd()){
    showMessage("Insert a writable SD card",Screen::ConnectionLogger);return false;
  }
  // Finish writing any events from the previous session to its original CSV
  // before choosing a fresh filename. Never mix two monitoring sessions.
  if(!connLogFlush()){
    showMessage("Cannot save previous log;\ncheck SD card first",Screen::ConnectionLogger);
    return false;
  }
  if(!connLogQueue)connLogQueue=xQueueCreate(48,sizeof(ConnLogSample));
  if(!connLogQueue){
    showMessage("Logger queue allocation failed",Screen::ConnectionLogger);return false;
  }
  // Register once, retaining the queue for the lifetime of the firmware.
  // Arduino invokes these callbacks from another FreeRTOS task.
  if(!connLogCallbacksRegistered){
    WiFi.onEvent(connLogWifiEvent,ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
    WiFi.onEvent(connLogWifiEvent,ARDUINO_EVENT_WIFI_STA_GOT_IP);
    WiFi.onEvent(connLogWifiEvent,ARDUINO_EVENT_WIFI_STA_STOP);
    connLogCallbacksRegistered=true;
  }
  if(!connLogWorkerHandle){
    if(xTaskCreate(connLogWorkerTask,"connection_log",6144,nullptr,1,
                   &connLogWorkerHandle)!=pdPASS){
      connLogWorkerHandle=nullptr;
      showMessage("Logger task allocation failed",Screen::ConnectionLogger);
      return false;
    }
  }
  // Allocate the destination only after the worker has been created; leave
  // existing files untouched, even if multiple starts happen in one second.
  const uint64_t startedUptime=connLogUptime();
  const time_t startedUtc=time(nullptr);
  String selectedPath;
  if(!connLogUniquePath(startedUtc,startedUptime,selectedPath)){
    showMessage("Cannot allocate CSV filename",Screen::ConnectionLogger);
    return false;
  }
  File test=SD.open(selectedPath.c_str(),FILE_WRITE);
  if(!test){showMessage("Cannot create log CSV",Screen::ConnectionLogger);return false;}
  test.close();
  connLogFilePath=selectedPath;
  connLogFileNeedsUtcName=!connLogClockValid(startedUtc);
  connLogStartedUptime=startedUptime;
  ++connLogSession;
  connLogWifi=(WiFi.status()==WL_CONNECTED &&
               WiFi.localIP()!=IPAddress(0,0,0,0))?1:0;
  connLogInternet=connLogWifi? -1:0; // unknown until first TCP probe
  connLogHadClock=false;
  connLogSamples=connLogEvents=connLogDropped=0;
  connLogQueueDrops.store(0);
  xQueueReset(connLogQueue);
  connLogSsid=connLogWifi==1?WiFi.SSID():"";
  connLogLastEvent="";connLogError="";
  connLogHeartbeatAt=millis();connLogRetryAt=millis();
  connLogNextFlushAt=millis()+5000;
  connLogLastDrawAt=0;
  time_t initialUtc;uint16_t initialUtcMs;
  connLogReadUtc(initialUtc,initialUtcMs);
  const uint64_t initialMs=connLogUptimeMs();
  connLogRecord("LOGGER_STARTED",initialMs,initialUtc,0,initialUtcMs);
  connLogRecord("INITIAL_STATE",initialMs,initialUtc,0,initialUtcMs);
  connLogFlush();
  WiFi.setAutoReconnect(true);
  connLogActive.store(true);
  return true;
}
static void connLogStop(){
  if(!connectionLoggerRunning())return;
  connLogActive.store(false);
  ++connLogSession;  // discard any outstanding background result
  time_t stoppedUtc;uint16_t stoppedUtcMs;
  connLogReadUtc(stoppedUtc,stoppedUtcMs);
  connLogRecord("LOGGER_STOPPED",connLogUptimeMs(),stoppedUtc,0,stoppedUtcMs);
  connLogFlush();
}

static void connLogTick(){
  // Main task owns all SD writes and all display interaction.
  if(!connectionLoggerRunning())return;
  bool changed=false;
  bool stateChanged=false;
  ConnLogSample s{};
  while(connLogQueue && xQueueReceive(connLogQueue,&s,0)==pdTRUE){
    if(s.session!=connLogSession.load())continue;
    const bool wifiEvent=s.kind==1;
    if(!wifiEvent)++connLogSamples;
    const bool validClock=connLogClockValid(s.utc);
    // Rename unsynchronised session file once a reliable UTC timestamp exists.
    if(validClock && connLogFileNeedsUtcName && sdReady && !usbActive &&
       connLogFlush()){
      const uint64_t elapsed=s.uptimeMs/1000ULL>=connLogStartedUptime?
        s.uptimeMs/1000ULL-connLogStartedUptime:0;
      const time_t startUtc=(time_t)((int64_t)s.utc-(int64_t)elapsed);
      String target;
      if(connLogUniquePath(startUtc,connLogStartedUptime,target) &&
         SD.rename(connLogFilePath.c_str(),target.c_str())){
        connLogFilePath=target;
        connLogFileNeedsUtcName=false;
        connLogError="";
      }
    }
    if(s.wifi){
      String nowSsid=WiFi.SSID();
      if(connLogWifi==1 && nowSsid.length() && nowSsid!=connLogSsid){
        connLogSsid=nowSsid;
        connLogRecord("SSID_CHANGED",s.uptimeMs,s.utc,s.rssi,s.utcMs);
      }else if(nowSsid.length())connLogSsid=nowSsid;
    }
    if(connLogWifi<0){
      connLogWifi=s.wifi;
      connLogInternet=wifiEvent?(s.wifi?-1:0):s.internet;
      stateChanged=true;
      connLogRecord("INITIAL_STATE",s.uptimeMs,s.utc,s.rssi,s.utcMs);
    }else{
      if(connLogWifi!=(int8_t)s.wifi){
        stateChanged=true;
        const int8_t previousInternet=connLogInternet;
        connLogWifi=s.wifi;
        if(!s.wifi)connLogInternet=0;
        // Record the actual Wi-Fi driver event time, even if the link has
        // recovered by the time the main loop drains the queue.
        connLogRecord(s.wifi?"WIFI_RESTORED":"WIFI_LOST",
                      s.uptimeMs,s.utc,s.rssi,s.utcMs);
        if(!s.wifi && previousInternet==1){
          connLogRecord("INTERNET_LOST",s.uptimeMs,s.utc,s.rssi,s.utcMs);
        }
      }
      // Driver events cannot prove internet accessibility. The existing
      // three-second public TCP probes remain the sole source of that state.
      if(!wifiEvent && connLogInternet!=(int8_t)s.internet){
        stateChanged=true;
        const bool previouslyUnknown=connLogInternet<0;
        connLogInternet=s.internet;
        connLogRecord(previouslyUnknown?"INTERNET_INITIAL_STATE":
                      s.internet?"INTERNET_RESTORED":"INTERNET_LOST",
                      s.uptimeMs,s.utc,s.rssi,s.utcMs);
      }
    }
    if(!wifiEvent){
      if(validClock && !connLogHadClock)
        connLogRecord("CLOCK_SYNCHRONISED",s.uptimeMs,s.utc,s.rssi,s.utcMs);
      connLogHadClock=validClock;
      if((uint32_t)(millis()-connLogHeartbeatAt)>=CONN_LOG_HEARTBEAT_MS){
        connLogRecord("HEARTBEAT",s.uptimeMs,s.utc,s.rssi,s.utcMs);
        connLogHeartbeatAt=millis();
      }
    }
    connLogFlush();
    connLogNextFlushAt=millis()+5000;
    changed=true;
  }
  // A saturated event queue must not masquerade as a flawless connection.
  const uint32_t missed=connLogQueueDrops.exchange(0);
  if(missed){
    connLogDropped+=missed;
    time_t utc;uint16_t msec;connLogReadUtc(utc,msec);
    connLogRecord("WIFI_EVENT_QUEUE_OVERFLOW",connLogUptimeMs(),utc,0,msec);
    connLogFlush();
    connLogError="WiFi events dropped (queue full)";
    changed=true;
  }
  // If a card was temporarily removed, retry buffered writes on remount.
  if(!connLogPending.empty() && sdReady && !usbActive &&
     (int32_t)(millis()-connLogNextFlushAt)>=0){
    connLogNextFlushAt=millis()+5000;
    if(connLogFlush())changed=true;
  }
  // Respect the existing Auto WiFi setting while periodically trying to
  // recover from a router outage. Never interfere with manual connect UI.
  if(autoWifi && !httpHotspotActive && wifiTarget.length() &&
     screen!=Screen::WifiConnecting && WiFi.status()!=WL_CONNECTED &&
     (uint32_t)(millis()-connLogRetryAt)>=120000UL){
    connLogRetryAt=millis();
    WiFi.reconnect();
  }
  // Avoid redrawing the whole LCD every three seconds during a long run.
  if(changed && screen==Screen::ConnectionLogger &&
     (stateChanged || (uint32_t)(millis()-connLogLastDrawAt)>=10000UL)){
    connLogLastDrawAt=millis();
    draw();
  }
}
