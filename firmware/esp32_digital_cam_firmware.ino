#include "esp_camera.h"
#include <TFT_eSPI.h>
#include <FS.h>    // added: needed for SD/File types
#include <SPI.h>   // added: shared SPI bus
#include <SD.h>    // added: saving JPEGs
#include "img_converters.h"
#include <vector>
#include <algorithm>

std::vector<String> galleryFiles;
int galleryIndex = -1;

// Create tft object
TFT_eSPI tft = TFT_eSPI(); 

// --- added: shutter button + SD ---
#define BUTTON_PIN    21   // INPUT_PULLUP, button pulls to GND
#define SD_CS_PIN     40   // SD shares the SPI bus with the TFT

// --- Mode & State Machine Variables ---
enum CameraMode { VIEWFINDER, VIEW_MODE };
CameraMode currentMode = VIEWFINDER;

const uint32_t DOUBLE_CLICK_TIME = 600; 

// Volatile variables are required when using hardware interrupts
volatile uint32_t lastInterruptTime = 0;
volatile bool singleClickPending = false;
volatile bool doubleClickDetected = false;

File rootDir;

// Hardware Interrupt Service Routine (ISR)
void IRAM_ATTR buttonISR() {
  uint32_t interruptTime = millis();
  
  // Increased to 200ms to filter out the mechanical "release bounce"
  if (interruptTime - lastInterruptTime > 200) { 
    if (singleClickPending) {
       // A click was already pending, so this must be the second click!
       if (interruptTime - lastInterruptTime < DOUBLE_CLICK_TIME) {
           doubleClickDetected = true;
           singleClickPending = false; // Clear the single click
       }
    } else {
       // First click detected
       singleClickPending = true;
    }
    lastInterruptTime = interruptTime;
  }
}

// PIN map for OV5640
#define CAM_PIN_PWDN  -1 // Power-down mode not used
#define CAM_PIN_RESET 42 
#define CAM_PIN_XCLK  10
#define CAM_PIN_SDA   4
#define CAM_PIN_SCL   5

#define CAM_PIN_D9    9
#define CAM_PIN_D8    11
#define CAM_PIN_D7    12
#define CAM_PIN_D6    15
#define CAM_PIN_D5    17
#define CAM_PIN_D4    6
#define CAM_PIN_D3    18
#define CAM_PIN_D2    16

#define CAM_PIN_VSYNC 7
#define CAM_PIN_HSYNC 8
#define CAM_PIN_PCLK  13

static uint16_t *previewBuf = nullptr;

// Global variable for OV5640 pin setup
static camera_config_t camera_config = {
  .pin_pwdn = CAM_PIN_PWDN,
  .pin_reset = CAM_PIN_RESET,
  .pin_xclk = CAM_PIN_XCLK,
  .pin_sccb_sda = CAM_PIN_SDA,
  .pin_sccb_scl = CAM_PIN_SCL,

  // esp32_camera calls pins d[0:7] but on the actual sensor we use pins d[2:9]
  .pin_d7 = CAM_PIN_D9,
  .pin_d6 = CAM_PIN_D8,
  .pin_d5 = CAM_PIN_D7,
  .pin_d4 = CAM_PIN_D6,
  .pin_d3 = CAM_PIN_D5,
  .pin_d2 = CAM_PIN_D4,
  .pin_d1 = CAM_PIN_D3,
  .pin_d0 = CAM_PIN_D2,
  .pin_vsync = CAM_PIN_VSYNC,
  .pin_href = CAM_PIN_HSYNC,
  .pin_pclk = CAM_PIN_PCLK,

  .xclk_freq_hz = 20000000,
  .ledc_timer = LEDC_TIMER_0, // ledc_timer selects which of 
  // the ESP32's internal hardware stopwatches will be used as the metronome to keep xlck steady.
  .ledc_channel = LEDC_CHANNEL_0, // ESP32 has multiple lanes to route these signals.
  // .ledc_channel selects which lane to carry the 20MHz beat to XCLK pin.
  // We use defaults LEDC_TIMER_0 and LEDC_CHANNEL_0.

  // Init at the MAX resolution/format we'll ever capture at (UXGA/JPEG).
  // esp_camera_init() sizes its internal DMA/frame buffers once, based on
  // whatever's set here — later calls to set_framesize()/set_pixformat()
  // only change the sensor's output registers, they do NOT grow the
  // buffers. If we init small (QVGA) and later ask the sensor for a
  // bigger frame (UXGA), the sensor happily streams it but the
  // already-fixed small buffer overflows -> FB-OVF / FB-SIZE mismatches
  // forever, because the ceiling was never big enough. Init big, then
  // downscale for preview right after (see camera_init() below), and
  // there's room to step back up to UXGA at capture time.
  .pixel_format = PIXFORMAT_JPEG,
  .frame_size = FRAMESIZE_UXGA, //1600x1200 ceiling; preview drops to QVGA right after init

  // Need jpeg_quality for when we switch to JPEG mode when taking a photo.
  .jpeg_quality = 12, //0-63, for OV5640, lower is higher quality. 
  .fb_count = 2, //frame_buffer count. How many slots in PSRAM to reserve for incoming images
  // If fb_count = 1, MCU must waut until camera finishs a frame before it can be sent to display.
  // We want to be able to write data into Buffer A while display reads image in Buffer B.
  .grab_mode = CAMERA_GRAB_LATEST//CAMERA_GRAB_WHEN_EMPTY. Puts the latest image data
  // into PSRAM buffer. If set to CAMERA_GRAB_WHEN_EMPTY, only fills buffer once display has read
  // and emptied buffer.
};

// ----- OV5640 METHODS -----

esp_err_t camera_init(){
    if(CAM_PIN_PWDN != -1){
        pinMode(CAM_PIN_PWDN, OUTPUT);
        digitalWrite(CAM_PIN_PWDN, LOW);
    }

    // --- 3. initialize the camera ---
    esp_err_t err = esp_camera_init(&camera_config);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Camera Init Failed");
        return err;
    }

    previewBuf = (uint16_t *)heap_caps_malloc(320 * 240 * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
    if (!previewBuf) {
      Serial.println("Failed to allocate preview buffer in PSRAM");
      while (true) { delay(300); }
    }

    // Buffers are now sized for UXGA/JPEG (see camera_config above). Drop
    // down to RGB565/QVGA for the live preview — this fits comfortably
    // inside that ceiling, unlike going the other direction.
    sensor_t *s = esp_camera_sensor_get();
    s->set_framesize(s, FRAMESIZE_QVGA);

    return ESP_OK;
}

esp_err_t camera_capture() {
  camera_fb_t * fb = esp_camera_fb_get();
  if (!fb) {
    Serial.println("Here");
    ESP_LOGE(TAG, "Camera Capture Failed");
    return ESP_FAIL;
  }

  // Drops leftover high-res frames from the queue to prevent memory corruption
  if (fb->width > 320 || fb->height > 240) {
    esp_camera_fb_return(fb);
    return ESP_OK;
  }

  if (!jpg2rgb565(fb->buf, fb->len, (uint8_t *)previewBuf, JPG_SCALE_NONE)) {
  Serial.println("JPEG decode failed");
  esp_camera_fb_return(fb);
  return ESP_FAIL;
  }

  uint16_t w = fb->width;
  uint16_t h = fb->height;

  tft.startWrite();
  tft.setAddrWindow(0, 0, w, h);
  tft.pushPixels(previewBuf, w * h);
  tft.endWrite();

  esp_camera_fb_return(fb);
  return ESP_OK;
}

// --- added: shutter button + SD save ---

// Finds the next free IMG_####.JPG so shots don't overwrite across reboots.
const char* nextFilename() {
  static int fileIndex = -1; 
  static char name[32]; 
  
  // On the first photo taken after powering on, find the absolute highest file number
  if (fileIndex == -1) {
    fileIndex = 0;
    File root = SD.open("/");
    if (root) {
      File file = root.openNextFile();
      while (file) {
        if (!file.isDirectory()) {
          String fname = file.name();
          
          if ((fname.endsWith(".JPG") || fname.endsWith(".jpg")) && fname.indexOf("._") == -1) {
            int underscoreIndex = fname.lastIndexOf('_');
            int dotIndex = fname.lastIndexOf('.');
            
            if (underscoreIndex != -1 && dotIndex != -1) {
              // Extract the number part (e.g., "0008" -> 8)
              int fileNum = fname.substring(underscoreIndex + 1, dotIndex).toInt();
              if (fileNum >= fileIndex) {
                fileIndex = fileNum + 1; // Set index to one higher than the max found
              }
            }
          }
        }
        file.close();
        file = root.openNextFile();
      }
      root.close();
    }
  }
  
  snprintf(name, sizeof(name), "/IMG_%04d.JPG", fileIndex);
  fileIndex++; // Prepare for the next photo
  return name;
}


// Switches the sensor to JPEG at a higher resolution, grabs one frame,
// writes it to SD, then switches back to the RGB565/QVGA preview settings.
bool takePhotoAndSave() {
  Serial.println("1. Generating filename...");
  const char* filename = nextFilename(); // No String allocation
  
  sensor_t *s = esp_camera_sensor_get();

  Serial.println("2. Setting UXGA resolution...");
  s->set_framesize(s, FRAMESIZE_UXGA);
  s->set_quality(s, 10);
  delay(150); // Give the sensor time to physically switch modes

  Serial.println("3. Flushing stale frames...");
  camera_fb_t *fb = esp_camera_fb_get(); 
  if (fb) esp_camera_fb_return(fb);
  fb = esp_camera_fb_get(); 
  if (fb) esp_camera_fb_return(fb);
  
  Serial.println("4. Grabbing high-res frame...");
  fb = esp_camera_fb_get();

  delay(100);

  bool ok = false;

  if (!fb) {
    Serial.println("Error: Photo capture failed");
  } else if (fb->format != PIXFORMAT_JPEG) {
    Serial.println("Error: Frame was not JPEG");
    esp_camera_fb_return(fb);
  } else {
    Serial.println("5. Opening SD file...");

    digitalWrite(TFT_CS, HIGH);

    File file = SD.open(filename, FILE_WRITE);
    if (!file) {
      Serial.printf("Failed to open %s for writing\n", filename);
    } else {
      Serial.println("6. Writing to SD card...");
      
      static uint8_t sram_buf[2048]; 
      size_t bytes_left = fb->len;
      uint8_t *psram_ptr = fb->buf;
      
      while (bytes_left > 0) {
        size_t chunk = (bytes_left > sizeof(sram_buf)) ? sizeof(sram_buf) : bytes_left;
        memcpy(sram_buf, psram_ptr, chunk);
        file.write(sram_buf, chunk);
        psram_ptr += chunk;
        bytes_left -= chunk;
      }
      file.close();
      Serial.printf("Saved %s (%u bytes)\n", filename, fb->len);
      ok = true;
    }
    esp_camera_fb_return(fb);
  }

  Serial.println("7. Restoring QVGA preview...");
  s->set_framesize(s, FRAMESIZE_QVGA);

  // Give the sensor more time to physically stabilize its PLL clocks
  delay(300); 

  // --- CRITICAL FIX: Flush at least 4 corrupted transition frames ---
  for (int i = 0; i < 4; i++) {
    camera_fb_t *flush_fb = esp_camera_fb_get(); 
    if (flush_fb) {
      esp_camera_fb_return(flush_fb);
    }
  }
  
  return ok;
}

// Debounced shutter check; call every loop().
void checkShutterButton() {
  // 1. Check if a single click happened and the time window closed
  if (singleClickPending && (millis() - lastInterruptTime > DOUBLE_CLICK_TIME)) {
    singleClickPending = false; // Reset flag
    
    Serial.println("Single Click Registered");
    if (currentMode == VIEWFINDER) {
      takePhotoAndSave();
    } else if (currentMode == VIEW_MODE) {
      showNextImage();
    }
  }

  // 2. Check if the interrupt caught a double click
  if (doubleClickDetected) {
    doubleClickDetected = false; 
    
    Serial.println("Double Click Registered");
    if (currentMode == VIEWFINDER) {
      currentMode = VIEW_MODE;
      Serial.println("Switched to VIEW MODE");
      
      buildGalleryList(); // Scan the FAT system immediately
      showNextImage();
    } else {
      currentMode = VIEWFINDER;
      Serial.println("Switched to VIEWFINDER");
      
      galleryFiles.clear(); // Free the memory while using the camera
    }
  }
}
// --- end added ---

void displayImageFromSD(File& file) {
  size_t fileSize = file.size();
  
  // Allocate PSRAM for the raw JPG and a temporary 400x300 decode buffer
  uint8_t *jpgBuf = (uint8_t *)heap_caps_malloc(fileSize, MALLOC_CAP_SPIRAM);
  uint16_t *tempDecodeBuf = (uint16_t *)heap_caps_malloc(400 * 300 * sizeof(uint16_t), MALLOC_CAP_SPIRAM);
  
  if (!jpgBuf || !tempDecodeBuf) {
    Serial.println("PSRAM allocation failed");
    if (jpgBuf) free(jpgBuf);
    if (tempDecodeBuf) free(tempDecodeBuf);
    return;
  }
  
  file.read(jpgBuf, fileSize);
  
  // Decode at 1/4 scale (1600x1200 becomes 400x300)
  bool decoded = jpg2rgb565(jpgBuf, fileSize, (uint8_t *)tempDecodeBuf, JPG_SCALE_4X);
  
  if (decoded) {
    // Nearest-neighbor downsample from 400x300 to 320x240
    for (int y = 0; y < 240; y++) {
      int srcY = (y * 300) / 240; // Map destination Y to source Y
      for (int x = 0; x < 320; x++) {
        int srcX = (x * 400) / 320; // Map destination X to source X
        
        // Copy pixel from the 400x300 buffer directly into your 320x240 preview buffer
        previewBuf[y * 320 + x] = tempDecodeBuf[srcY * 400 + srcX];
      }
    }
    
    tft.startWrite();
    tft.setAddrWindow(0, 0, 320, 240);
    tft.pushPixels(previewBuf, 320 * 240);
    tft.endWrite();
  } else {
    Serial.println("JPEG decode failed");
  }
  
  free(jpgBuf); 
  free(tempDecodeBuf); 
}

void showNextImage() {
  if (galleryFiles.empty()) {
    tft.fillScreen(TFT_BLACK);
    tft.setCursor(0, 0);
    tft.setTextColor(TFT_WHITE);
    tft.println("No images found.");
    return;
  }

  // Loop back to the newest image if we reach the end
  if (galleryIndex < 0) {
    galleryIndex = galleryFiles.size() - 1; 
  }

  File file = SD.open(galleryFiles[galleryIndex]);
  if (file) {
    displayImageFromSD(file);
    file.close();
  } else {
    Serial.println("Failed to open file from list");
  }
  
  galleryIndex--; // Move backwards to the next oldest file
}

void buildGalleryList() {
  galleryFiles.clear();
  File root = SD.open("/");
  if (!root) return;
  
  File file = root.openNextFile();
  while (file) {
    if (!file.isDirectory()) {
      String name = file.name();
      if ((name.endsWith(".JPG") || name.endsWith(".jpg")) && name.indexOf("._") == -1) {
        // SD.open requires a leading slash
        if (!name.startsWith("/")) name = "/" + name; 
        galleryFiles.push_back(name);
      }
    }
    file.close();
    file = root.openNextFile();
  }
  root.close();
  
  // Sort alphabetically (which inherently sorts chronologically)
  std::sort(galleryFiles.begin(), galleryFiles.end());
  
  // Set index to the very end of the list (the newest file)
  galleryIndex = galleryFiles.size() - 1; 
}

void setup() {
  delay(3000);
  Serial.begin(115200);
  
  esp_err_t err = camera_init();
  if (err != ESP_OK) {
    Serial.println("Failed to initialize camera...");
    while(true) { delay(300); }
  }

  Serial.println("Camera is ready!");

  pinMode(BUTTON_PIN, INPUT_PULLUP);
  // Tell the ESP32 to run buttonISR() the instant the pin voltage falls (gets pressed)
  attachInterrupt(digitalPinToInterrupt(BUTTON_PIN), buttonISR, FALLING);

  // Keep both Chip Selects HIGH so neither device speaks out of turn
  pinMode(SD_CS_PIN, OUTPUT);
  digitalWrite(SD_CS_PIN, HIGH);
  pinMode(TFT_CS, OUTPUT);   
  digitalWrite(TFT_CS, HIGH);

  // 1. Let the display initialize FIRST. This configures the HSPI bus automatically.
  tft.init();
  tft.setSwapBytes(true);
  tft.setRotation(1);

  delay(1000);

  // 2. Now attach the SD card to the global SPI bus that the TFT just configured.
  if (!SD.begin(SD_CS_PIN, tft.getSPIinstance())) {
    tft.fillScreen(TFT_RED);
    Serial.println("SD card init failed");
  } else {
    tft.fillScreen(TFT_GREEN);
    Serial.println("SD card OK");
  }

  Serial.println("Starting camera...");

  delay(1500);
}

void loop() {
  checkShutterButton();  
  
  if (currentMode == VIEWFINDER) {
    camera_capture();
  }
}
