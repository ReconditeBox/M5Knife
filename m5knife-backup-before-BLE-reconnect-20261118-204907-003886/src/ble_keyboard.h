// M5Knife v0.8.1-dev Bluetooth LE HID keyboard
// Built for M5Cardputer 1.1.1 and Arduino ESP32 2.0.16 (PlatformIO espressif32@6.7.0).
// No new PlatformIO dependencies. G0 remains a LOCAL escape button.
#pragma once
#include <BLEServer.h>
#include <BLEHIDDevice.h>
#include <BLEAdvertising.h>
#include <BLESecurity.h>
#include <HIDTypes.h>

// Standard 8-byte keyboard input report (6-key rollover), Report ID 1.
// Modifier bits: Ctrl/Shift/Alt/GUI. An LED output report is also described.
static const uint8_t M5KNIFE_HID_REPORT_MAP[] = {
  0x05,0x01, 0x09,0x06, 0xA1,0x01, 0x85,0x01,
  0x05,0x07, 0x19,0xE0, 0x29,0xE7, 0x15,0x00, 0x25,0x01,
  0x75,0x01, 0x95,0x08, 0x81,0x02,
  0x95,0x01, 0x75,0x08, 0x81,0x01,
  0x95,0x06, 0x75,0x08, 0x15,0x00, 0x25,0x65,
  0x05,0x07, 0x19,0x00, 0x29,0x65, 0x81,0x00,
  0x95,0x05, 0x75,0x01, 0x05,0x08, 0x19,0x01, 0x29,0x05,
  0x91,0x02, 0x95,0x01, 0x75,0x03, 0x91,0x01,
  0xC0
};
struct M5KnifeHidReport {
  uint8_t modifiers;
  uint8_t reserved;
  uint8_t key[6];
};
static_assert(sizeof(M5KnifeHidReport)==8,"Bluetooth HID report must be 8 bytes");

static int bluetoothMenuIndex=0;
static volatile bool btKeyboardConnected=false;
static volatile bool btKeyboardRestartAdvertising=false;
static bool btKeyboardActive=false;
static bool btKeyboardConfigured=false;
static bool btKeyboardDisplayedConnected=false;
static bool btKeyboardWaitForRelease=false;
static bool btKeyboardLastReportValid=false;
static M5KnifeHidReport btKeyboardLastReport={};
static BLEHIDDevice* btHid=nullptr;
static BLEServer* btServer=nullptr;
static BLECharacteristic* btInput=nullptr;

class M5KnifeKeyboardCallbacks: public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    btKeyboardConnected=true;
    btKeyboardRestartAdvertising=false;
  }
  void onDisconnect(BLEServer*) override {
    btKeyboardConnected=false;
    if(btKeyboardActive)btKeyboardRestartAdvertising=true;
  }
};

// M5Cardputer 1.1.1 does NOT translate Fn-layer keys into HID usages. Decode
// actual matrix positions only when Fn is held, avoiding accidental letters.
static uint8_t btFnHidCode(char key) {
  switch(key) {
    case '`':return 0x29;  // Escape
    case '1':return 0x3A;  case '2':return 0x3B;
    case '3':return 0x3C;  case '4':return 0x3D;
    case '5':return 0x3E;  case '6':return 0x3F;
    case '7':return 0x40;  case '8':return 0x41;
    case '9':return 0x42;  case '0':return 0x43;
    case '-':return 0x44;  case '=':return 0x45; // F11/F12
    case ';':return 0x52;  // Up
    case ',':return 0x50;  // Left
    case '.':return 0x51;  // Down
    case '/':return 0x4F;  // Right
    case KEY_BACKSPACE:return 0x4C; // Forward Delete
    default:return 0;
  }
}
static M5KnifeHidReport btMakeReport(const Keys& state){
  M5KnifeHidReport report={};
  report.modifiers=state.modifiers;
  // Cardputer's Opt key has no HID modifier in library 1.1.1.
  // Map it to left GUI (Windows / Command) on the connected host.
  if(state.opt)report.modifiers|=0x08;
  size_t count=0;
  if(state.fn){
    const auto& positions=M5Cardputer.Keyboard.keyList();
    for(const auto& pos:positions){
      uint8_t usage=btFnHidCode(
        M5Cardputer.Keyboard.getKeyValue(pos).value_first);
      if(usage && count<6)report.key[count++]=usage;
    }
  }else{
    for(uint8_t usage:state.hid_keys){
      // The ASCII->HID map can tag keys with bit7 to request Shift.
      // Never send this marker as an actual key usage.
      if(usage&0x80){report.modifiers|=0x02;usage&=0x7F;}
      if(usage && count<6)report.key[count++]=usage;
    }
  }
  return report;
}
static void btSendReport(const M5KnifeHidReport& report){
  if(!btKeyboardActive || !btKeyboardConnected || !btInput)return;
  btInput->setValue((uint8_t*)&report,sizeof(report));
  btInput->notify();
}
static void stopBluetoothKeyboard(){
  if(!btKeyboardActive)return;
  if(btKeyboardConnected){
    // Release ALL keys before disconnection so the host cannot retain Ctrl etc.
    M5KnifeHidReport empty={};
    btSendReport(empty);
    delay(20);
  }
  btKeyboardActive=false;
  btKeyboardRestartAdvertising=false;
  BLEAdvertising* advertising=BLEDevice::getAdvertising();
  if(advertising)advertising->stop();
  if(btKeyboardConnected && btServer){
    btServer->disconnect(btServer->getConnId());
    delay(30);
  }
  btKeyboardConnected=false;
  btKeyboardWaitForRelease=false;
  btKeyboardLastReportValid=false;
  btKeyboardDisplayedConnected=false;
  // Keep the HID service allocated: repeated visits should not fragment heap.
  // The scanner can still run in its own menu while HID is not advertising.
}
static void drawBluetoothMenu(){
  header("BLUETOOTH");
  line(25,"Choose a Bluetooth tool",false,ACCENT);
  line(49,"BLE Explorer / Scan",bluetoothMenuIndex==0);
  line(66,"Bluetooth Keyboard",bluetoothMenuIndex==1);
  footer("Up/Down  Enter open  B/G0 back");
}
static void drawBluetoothKeyboard(){
  header("BT KEYBOARD");
  line(24,"M5Knife Keyboard",false,ACCENT);
  line(45,btKeyboardConnected?"Status: CONNECTED":"Status: ADVERTISING",
       false,btKeyboardConnected?ACCENT:WARN);
  line(64,btKeyboardConnected?"Type on Cardputer":"Pair from computer/phone");
  line(83,"Fn+arrows  Fn+1..= F1-F12",false,MUTED);
  line(101,"G0 disconnects / exits",false,MUTED);
  footer("G0 exit   Keys sent over BLE");
}
static void startBluetoothKeyboard(){
  if(btKeyboardActive)return;
  if(!btKeyboardConfigured){
    // Both scanner and HID use the same BLE stack and device name.
    // Do not deinit/reinit the radio between tools (avoids stale BLE state).
    if(!bleInitialized){
      BLEDevice::init("M5Knife Keyboard");
      bleInitialized=true;
    }
    btServer=BLEDevice::createServer();
    btServer->setCallbacks(new M5KnifeKeyboardCallbacks());
    btHid=new BLEHIDDevice(btServer);
    btInput=btHid->inputReport(1);
    btHid->outputReport(1);
    btHid->manufacturer()->setValue("M5Knife");
    btHid->pnp(0x02,0x303A,0x0801,0x0100);
    btHid->hidInfo(0x00,0x01);
    btHid->reportMap((uint8_t*)M5KNIFE_HID_REPORT_MAP,
                     sizeof(M5KNIFE_HID_REPORT_MAP));
    // This is a local keyboard paired by the host, not an open text receiver.
    BLESecurity security;
    security.setAuthenticationMode(ESP_LE_AUTH_BOND);
    security.setCapability(ESP_IO_CAP_NONE);
    btHid->startServices();
    BLEAdvertising* advertising=BLEDevice::getAdvertising();
    advertising->setAppearance(HID_KEYBOARD);
    advertising->addServiceUUID(btHid->hidService()->getUUID());
    advertising->setScanResponse(true);
    btKeyboardConfigured=true;
  }
  btKeyboardConnected=false;
  btKeyboardRestartAdvertising=false;
  btKeyboardDisplayedConnected=false;
  btKeyboardLastReportValid=false;
  // Ignore the Enter key used to open the menu until ALL keys are released.
  btKeyboardWaitForRelease=true;
  btKeyboardActive=true;
  BLEDevice::getAdvertising()->start();
  screen=Screen::BluetoothKeyboard;
  drawBluetoothKeyboard();
}
static void bluetoothKeyboardTick(){
  if(!btKeyboardActive)return;
  if(btKeyboardRestartAdvertising){
    btKeyboardRestartAdvertising=false;
    if(!btKeyboardConnected)BLEDevice::startAdvertising();
  }
  if(btKeyboardConnected!=btKeyboardDisplayedConnected){
    btKeyboardDisplayedConnected=btKeyboardConnected;
    btKeyboardLastReportValid=false;
    drawBluetoothKeyboard();
  }
  if(btKeyboardWaitForRelease){
    if(M5Cardputer.Keyboard.keyList().empty())btKeyboardWaitForRelease=false;
    else return;
  }
  if(!btKeyboardConnected)return;
  const M5KnifeHidReport report=btMakeReport(M5Cardputer.Keyboard.keysState());
  if(!btKeyboardLastReportValid ||
     memcmp(&report,&btKeyboardLastReport,sizeof(report))!=0){
    btKeyboardLastReport=report;
    btKeyboardLastReportValid=true;
    btSendReport(report);
    lastInteraction=millis();
    applySettings();
  }
}
