// M5Knife v0.8.2-dev: read-only BLE advertising and GATT explorer.
// The user's tested v0.8.1 HID keyboard is unchanged; both share BLEDevice.
// Arduino-ESP32 2.0.16 / M5Cardputer 1.1.1 compatibility.
#pragma once
#include <BLEClient.h>
#include <BLERemoteService.h>
#include <BLERemoteCharacteristic.h>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

static std::vector<BLEAdvertisedDevice> bleExploreAdvertisements;
static size_t bleExploreSelected=0;
static int bleExploreDetailScroll=0;
static size_t bleExploreServiceSelected=0,bleExploreCharSelected=0;
static int bleExploreServiceScroll=0,bleExploreCharScroll=0;
static String bleExploreNotice;

struct M5BleCharacteristicInfo {
  String uuid;
  bool read=false,write=false,writeNoRsp=false,notify=false,indicate=false;
};
struct M5BleServiceInfo {
  String uuid;
  std::vector<M5BleCharacteristicInfo> chars;
};
static std::vector<M5BleServiceInfo> bleExploreServices;
static BLEAdvertisedDevice bleExploreTarget;
static BLEClient* bleExploreClient=nullptr;
static std::atomic<bool> bleExploreTaskActive(false);
static uint32_t bleExploreTaskStarted=0;
static bool bleExploreRecoveryNeeded=false;
static constexpr uint32_t BLE_GATT_SOFT_TIMEOUT_MS=18000;

static std::atomic<bool> bleExploreTaskDone(false);
static std::atomic<bool> bleExploreTaskCancel(false);
static std::atomic<bool> bleExploreTaskSuccess(false);
static String bleExploreTaskMessage;

static String bleShort(const String& source,int maxLen=33) {
  return (int)source.length()>maxLen?source.substring(0,maxLen-3)+"...":source;
}
static String bleHexByte(uint8_t value){
  char b[3];snprintf(b,sizeof(b),"%02X",(unsigned)value);return String(b);
}
static String bleHexBytes(const std::string& bytes,size_t start,size_t maxCount){
  String s;
  const size_t stop=std::min(bytes.size(),start+maxCount);
  for(size_t i=start;i<stop;i++){
    if(i>start)s+=" ";
    s+=bleHexByte((uint8_t)bytes[i]);
  }
  return s;
}
static String bleShortUUID(const String& uuid){
  // 16-bit assigned UUIDs arrive in the form 0000180f-0000-1000-8000-00805f9b34fb.
  if(uuid.length()==36 && uuid.substring(0,4)=="0000" &&
     uuid.substring(8)=="-0000-1000-8000-00805f9b34fb")
    return uuid.substring(4,8);
  return uuid;
}
static const char* bleUuidName(const String& uuid,bool service){
  String x=bleShortUUID(uuid);x.toLowerCase();
  if(service){
    if(x=="1800")return "Generic Access";
    if(x=="1801")return "Generic Attribute";
    if(x=="1802")return "Immediate Alert";
    if(x=="1804")return "TX Power";
    if(x=="1809")return "Thermometer";
    if(x=="180a")return "Device Info";
    if(x=="180d")return "Heart Rate";
    if(x=="180f")return "Battery";
    if(x=="1812")return "HID";
    if(x=="1816")return "Cycling";
    if(x=="181a")return "Environmental";
  }else{
    if(x=="2a00")return "Device Name";
    if(x=="2a01")return "Appearance";
    if(x=="2a19")return "Battery Level";
    if(x=="2a24")return "Model Number";
    if(x=="2a25")return "Serial Number";
    if(x=="2a26")return "Firmware Rev";
    if(x=="2a29")return "Manufacturer";
    if(x=="2a37")return "Heart Rate";
    if(x=="2a4a")return "HID Info";
    if(x=="2a4b")return "HID Report Map";
    if(x=="2a4d")return "HID Report";
    if(x=="2a6e")return "Temperature";
    if(x=="2a6f")return "Humidity";
  }
  return nullptr;
}
static void bleExplorerResetScan(){
  bleExploreAdvertisements.clear();
  bleExploreSelected=0;
  bleExploreDetailScroll=0;
}
static void bleExplorerCapture(BLEAdvertisedDevice& advertisement){
  bleExploreAdvertisements.push_back(advertisement);
}
static std::vector<String> bleExplorerAdvertLines(){
  std::vector<String> lines;
  if(bleExploreSelected>=bleExploreAdvertisements.size())return lines;
  BLEAdvertisedDevice& d=bleExploreAdvertisements[bleExploreSelected];
  const String name=d.haveName()?String(d.getName().c_str()):"(no name)";
  lines.push_back("Name: "+name);
  lines.push_back("MAC: "+String(d.getAddress().toString().c_str()));
  lines.push_back("RSSI: "+String(d.getRSSI())+" dBm");
  lines.push_back(String("Address type: ")+(d.getAddressType()==BLE_ADDR_TYPE_PUBLIC?"Public":"Random"));
  lines.push_back(d.haveTXPower()?"TX: "+String(d.getTXPower())+" dBm":"TX power: not advertised");
  lines.push_back(d.haveAppearance()?"Appearance: "+String(d.getAppearance()):"Appearance: unknown");
  if(d.haveManufacturerData()){
    const std::string raw=d.getManufacturerData();
    if(raw.size()>=2){
      const uint16_t id=(uint8_t)raw[0]|((uint16_t)(uint8_t)raw[1]<<8);
      char code[7];snprintf(code,sizeof(code),"0x%04X",(unsigned)id);
      lines.push_back(String("Company ID: ")+code);
    }
    lines.push_back("Manufacturer (hex):");
    for(size_t i=0;i<raw.size() && i<64;i+=10)
      lines.push_back(bleHexBytes(raw,i,10));
    if(raw.size()>64)lines.push_back("... remaining bytes omitted");
  }else lines.push_back("Manufacturer: none");
  const int count=d.getServiceUUIDCount();
  lines.push_back("Advertised services: "+String(count));
  for(int i=0;i<count && i<16;i++){
    String uuid=String(d.getServiceUUID(i).toString().c_str());
    const char* known=bleUuidName(uuid,true);
    if(known || bleShortUUID(uuid).length()<=28){
      lines.push_back(String(i+1)+": "+(known?String(known)+" ":String())+bleShortUUID(uuid));
    }else{
      lines.push_back("UUID "+String(i+1)+": "+uuid.substring(0,26));
      lines.push_back("  "+uuid.substring(26));
    }
  }
  if(count>16)lines.push_back("... more UUIDs omitted");
  if(d.haveServiceData()){
    const int n=std::min(d.getServiceDataCount(),d.getServiceDataUUIDCount());
    lines.push_back("Service data fields: "+String(n));
    for(int i=0;i<n && i<4;i++){
      String uuid=String(d.getServiceDataUUID(i).toString().c_str());
      lines.push_back("Data UUID: "+uuid.substring(0,22));
      if(uuid.length()>22)lines.push_back("  "+uuid.substring(22));
      std::string raw=d.getServiceData(i);
      for(size_t pos=0;pos<raw.size() && pos<40;pos+=10)
        lines.push_back(bleHexBytes(raw,pos,10));
      if(raw.size()>40)lines.push_back("... additional data omitted");
    }
  }
  return lines;
}
static void drawBleDetails(){
  header("BLE DEVICE");
  auto lines=bleExplorerAdvertLines();
  if(!bleExploreNotice.isEmpty())lines.push_back(bleExploreNotice);
  if(bleExploreDetailScroll>std::max(0,(int)lines.size()-7))
    bleExploreDetailScroll=std::max(0,(int)lines.size()-7);
  for(int i=0;i<7 && bleExploreDetailScroll+i<(int)lines.size();i++)
    line(21+i*14,bleShort(lines[bleExploreDetailScroll+i]));
  scrollIndicator((int)lines.size(),7,bleExploreDetailScroll);
  footer(bleExploreRecoveryNeeded?
         "GATT timeout: R restart  G0 home":
         "Up/Down details Enter GATT B scan");
}
static void drawBleConnecting(){
  header("GATT DISCOVERY");
  line(25,"Connecting to BLE device",false,ACCENT);
  if(bleExploreSelected<bleExploreAdvertisements.size()){
    BLEAdvertisedDevice& d=bleExploreAdvertisements[bleExploreSelected];
    line(44,bleShort(String(d.getAddress().toString().c_str())));
  }
  if(bleExploreRecoveryNeeded){
    line(63,"GATT timed out",false,WARN);
    line(81,"BLE worker may be stuck",false,WARN);
    line(98,"R: safe firmware restart",false,ACCENT);
    footer("R restart  G0 home  B back");
  }else{
    line(68,"Discovering services...",false,WARN);
    line(87,"May take several seconds",false,MUTED);
    footer("G0 home  B cancel / details");
  }
}
static void drawBleServices(){
  header("GATT SERVICES");
  int total=(int)bleExploreServices.size(),chars=0;
  for(const auto& s:bleExploreServices)chars+=(int)s.chars.size();
  line(21,String(total)+" services / "+String(chars)+" characteristics",false,ACCENT);
  if(total==0)line(56,"No services discovered",false,MUTED);
  for(int i=0;i<6 && bleExploreServiceScroll+i<total;i++){
    int n=bleExploreServiceScroll+i;
    const auto& svc=bleExploreServices[n];
    const char* known=bleUuidName(svc.uuid,true);
    String label=known?String(known):bleShortUUID(svc.uuid);
    line(37+i*13,bleShort(label+" ["+String(svc.chars.size())+"]",35),n==(int)bleExploreServiceSelected);
  }
  scrollIndicator(total,6,bleExploreServiceScroll,35,79);
  footer("Enter characteristics  B device");
}
static void drawBleCharacteristics(){
  header("GATT CHARS");
  if(bleExploreServiceSelected>=bleExploreServices.size())return;
  const auto& svc=bleExploreServices[bleExploreServiceSelected];
  line(21,"Service: "+bleShortUUID(svc.uuid).substring(0,24),false,ACCENT);
  for(int i=0;i<6 && bleExploreCharScroll+i<(int)svc.chars.size();i++){
    int n=bleExploreCharScroll+i;
    const auto& ch=svc.chars[n];
    const char* known=bleUuidName(ch.uuid,false);
    String label=known?String(known):bleShortUUID(ch.uuid);
    line(37+i*13,bleShort(label,35),n==(int)bleExploreCharSelected);
  }
  if(svc.chars.empty())line(53,"No characteristics",false,MUTED);
  scrollIndicator((int)svc.chars.size(),6,bleExploreCharScroll,35,79);
  footer("Enter details  B services");
}
static void drawBleCharacteristic(){
  header("CHAR DETAILS");
  if(bleExploreServiceSelected>=bleExploreServices.size())return;
  const auto& svc=bleExploreServices[bleExploreServiceSelected];
  if(bleExploreCharSelected>=svc.chars.size())return;
  const auto& ch=svc.chars[bleExploreCharSelected];
  const char* known=bleUuidName(ch.uuid,false);
  line(22,known?String(known):"Characteristic",false,ACCENT);
  line(37,"UUID:",false,MUTED);
  line(50,ch.uuid.substring(0,33));
  if(ch.uuid.length()>33)line(63,ch.uuid.substring(33));
  String rights;
  if(ch.read)rights+="READ ";
  if(ch.write)rights+="WRITE ";
  if(ch.writeNoRsp)rights+="WRITE-NR ";
  if(ch.notify)rights+="NOTIFY ";
  if(ch.indicate)rights+="INDICATE ";
  if(rights.isEmpty())rights="No standard properties";
  line(80,"Properties:",false,MUTED);
  line(94,bleShort(rights));
  line(108,"Metadata only; no GATT writes",false,MUTED);
  footer("B characteristics  G0 home");
}

// BLEClient::connect() in Arduino-ESP32 2.0.16 has no timeout argument.
// Run GATT discovery in a worker so G0 remains responsive. A cancelled
// worker completes its current BLE API call, disconnects and discards results.
// Only this worker uses bleExploreClient; it is allocated once because the
// old Bluedroid core retains a pointer to its last created BLE client.
static void bleExplorerGATTWorker(void*){
  std::vector<M5BleServiceInfo> found;
  String result="Connection failed / out of range";
  bool success=false;
  if(!bleExploreTaskCancel.load()){
    if(!bleExploreClient)bleExploreClient=BLEDevice::createClient();
    BLEClient* client=bleExploreClient;
    if(!client)result="Unable to allocate BLE client";
    else if(client->connect(&bleExploreTarget)){
      if(!bleExploreTaskCancel.load()){
        std::map<std::string,BLERemoteService*>* services=client->getServices();
        if(services){
          size_t totalChars=0;
          for(auto& pair:*services){
            if(bleExploreTaskCancel.load()||found.size()>=32||totalChars>=192)break;
            BLERemoteService* service=pair.second;
            if(!service)continue;
            M5BleServiceInfo svc;
            svc.uuid=String(service->getUUID().toString().c_str());
            std::map<std::string,BLERemoteCharacteristic*>* chars=service->getCharacteristics();
            if(chars)for(auto& cp:*chars){
              if(bleExploreTaskCancel.load()||svc.chars.size()>=32||totalChars>=192)break;
              BLERemoteCharacteristic* c=cp.second;
              if(!c)continue;
              M5BleCharacteristicInfo item;
              item.uuid=String(c->getUUID().toString().c_str());
              item.read=c->canRead();item.write=c->canWrite();
              item.writeNoRsp=c->canWriteNoResponse();
              item.notify=c->canNotify();item.indicate=c->canIndicate();
              svc.chars.push_back(item);totalChars++;
            }
            found.push_back(svc);
          }
        }
        if(!bleExploreTaskCancel.load()){
          success=true;
          result=found.empty()?"No public GATT services":"Discovery complete";
        }
      }
      if(client->isConnected()){
        client->disconnect();
        for(int retry=0;retry<25 && client->isConnected();retry++)vTaskDelay(pdMS_TO_TICKS(40));
      }
    }
  }
  if(!bleExploreTaskCancel.load() && success)bleExploreServices.swap(found);
  bleExploreTaskMessage=result;
  bleExploreTaskSuccess.store(success,std::memory_order_release);
  bleExploreTaskDone.store(true,std::memory_order_release);
  vTaskDelete(nullptr);
}
static void bleExplorerStartGatt(){
  if(bleExploreTaskActive.load() || btKeyboardActive ||
     bleExploreSelected>=bleExploreAdvertisements.size())return;
  bleExploreServices.clear();
  bleExploreTarget=bleExploreAdvertisements[bleExploreSelected];
  bleExploreTaskCancel.store(false);
  bleExploreTaskDone.store(false);
  bleExploreTaskSuccess.store(false);
  bleExploreTaskActive.store(true);
  bleExploreTaskStarted=millis();
  bleExploreRecoveryNeeded=false;
  bleExploreNotice="";
  screen=Screen::BleConnecting;
  drawBleConnecting();
  BaseType_t started=xTaskCreate(bleExplorerGATTWorker,"ble-gatt",12288,nullptr,1,nullptr);
  if(started!=pdPASS){
    bleExploreTaskActive.store(false);
    bleExploreNotice="Cannot start discovery task";
    screen=Screen::BleDetails;drawBleDetails();
  }
}
static void bleExplorerCancelGatt(){
  if(bleExploreTaskActive.load())bleExploreTaskCancel.store(true);
}
static void bleExplorerTick(){
  if(!bleExploreTaskActive.load())return;
  if(!bleExploreTaskDone.load(std::memory_order_acquire)){
    // BLEClient::connect()/getServices() may block inside ESP32 BLE 2.0.16.
    // A deadline marks the task for cancellation but does not try to delete
    // a task which is inside the BLE stack. Restart is explicit, from the UI.
    if(!bleExploreRecoveryNeeded &&
       (uint32_t)(millis()-bleExploreTaskStarted)>=BLE_GATT_SOFT_TIMEOUT_MS){
      bleExploreRecoveryNeeded=true;
      bleExploreTaskCancel.store(true);
      if(screen==Screen::BleConnecting)drawBleConnecting();
      else if(screen==Screen::BluetoothMenu)draw();
      else if(screen==Screen::BleDetails){
        bleExploreNotice="GATT timeout: restart BLE via menu";
        drawBleDetails();
      }
    }
    return;
  }
  const bool success=bleExploreTaskSuccess.load();
  bleExploreTaskActive.store(false);
  bleExploreTaskDone.store(false);
  const bool timedOut=bleExploreRecoveryNeeded;
  bleExploreRecoveryNeeded=false;
  if(screen!=Screen::BleConnecting){
    // The background SDK call eventually finished after the timeout.
    // Remove the stale restart warning when returning to these screens.
    if(timedOut && screen==Screen::BleDetails){
      bleExploreNotice="GATT timed out; worker released";
      drawBleDetails();
    }else if(timedOut && screen==Screen::BluetoothMenu)draw();
    return;
  }
  if(timedOut){
    bleExploreNotice="GATT timed out; task finished safely";
    screen=Screen::BleDetails;drawBleDetails();return;
  }
  if(success){
    bleExploreServiceSelected=bleExploreCharSelected=0;
    bleExploreServiceScroll=bleExploreCharScroll=0;
    screen=Screen::BleServices;drawBleServices();
  }else{
    bleExploreNotice=bleExploreTaskCancel.load()?"Discovery cancelled":bleExploreTaskMessage;
    screen=Screen::BleDetails;drawBleDetails();
  }
}
