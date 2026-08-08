# esp32-digital-camera
ECE hardware project for a microcontroller-based digital camera.

A custom digital camera built around an **ESP32-S3**, **OV5640 camera sensor**, **ILI9341 TFT display**, and **microSD card**. The camera provides a live viewfinder, captures high-resolution JPEG images, saves them to removable storage, and includes an on-device gallery for reviewing photos.

## Skills & Technologies
* Systems Architecture & Bring-up: **Hardware-software integration and co-debugging**, **System-level architecture tradeoffs**.
  
* Hardware & PCB design: **High-speed digital interfaces and signal integrity**, **KiCad PCB design**, **Power integrity and power architecture**, **Component selection and datasheet referencing**.
  
* Embedded Systems & Firmware: **Embedded firmware**, **Memory management**, **Peripheral protocols and Bus architecture**, **Hardware bring-up methodology**.

## Features

* Live QVGA camera preview
* 3.2-inch ILI9341 TFT display
* UXGA JPEG image capture
* Automatic image storage on a microSD card
* Sequential image filenames
* Single-button camera control
* Single-click photo capture
* Double-click gallery mode
* On-device photo browsing
* JPEG decoding and display using the ESP32-S3
* Shared SPI bus for the TFT display and microSD card
* PSRAM-backed image buffers
* Custom KiCad schematic and PCB layout
* Planned portable operation using a 3.7 V LiPo battery

## Demo

> Add photos, a GIF, or a short video of the camera here.

```text
Live Viewfinder → Press Button → Capture UXGA JPEG → Save to microSD

Double Click Button → Gallery Mode → Browse Saved Images
```

## Hardware

| Component                | Purpose                                                                      |
| ------------------------ | ---------------------------------------------------------------------------- |
| ESP32-S3 with 8 MB RAM   | Main microcontroller, camera interface, image processing, and system control |
| OV5640                   | Camera sensor                                                                |
| 3.2-inch ILI9341 TFT LCD | Live viewfinder and photo gallery                                            |
| microSD card module      | Stores captured JPEG images                                                  |
| Push button              | Shutter and gallery controls                                                 |
| 3.7 V LiPo battery       | Planned portable power source                                                |
| Buck converter           | Regulates battery power for the system                                       |
| Custom PCB               | Integrates the camera, display, storage, controls, and power circuitry       |

## System Architecture

```text
                 ┌──────────────┐
                 │   OV5640     │
                 │ Camera Sensor│
                 └──────┬───────┘
                        │
              Parallel Camera Data
                        │
                        ▼
                 ┌──────────────┐
                 │   ESP32-S3   │
                 │              │
                 │ Camera Driver│
                 │ JPEG Decoder │
                 │ PSRAM Buffers│
                 └──────┬───────┘
                        │
          ┌─────────────┴─────────────┐
          │                           │
          ▼                           ▼
 ┌────────────────┐         ┌────────────────┐
 │ ILI9341 TFT    │         │ microSD Card   │
 │ Live Preview   │         │ JPEG Storage   │
 │ Photo Gallery  │         │                │
 └────────────────┘         └────────────────┘
          ▲
          │
   Shutter/Gallery Button
```

## Operating Modes

The camera has two main operating modes.

### Viewfinder Mode

Viewfinder mode displays a live QVGA camera preview on the TFT.

A single button click:

1. Switches the OV5640 to UXGA resolution
2. Captures a high-resolution JPEG image
3. Saves the image to the microSD card
4. Returns the camera to QVGA preview mode
5. Flushes transition frames before resuming the live view

### Gallery Mode

A double click switches the camera from viewfinder mode to gallery mode.

When gallery mode opens:

1. The firmware scans the microSD card
2. JPEG filenames are added to a gallery list
3. The filenames are sorted alphabetically
4. The newest image is displayed first

A single click displays the next older image. After the oldest image is reached, the gallery returns to the newest image.

Double-clicking the button again exits gallery mode and returns to the live viewfinder.

## Button Controls

| Input        | Viewfinder Mode          | Gallery Mode                  |
| ------------ | ------------------------ | ----------------------------- |
| Single click | Capture and save a photo | Show the next older image     |
| Double click | Enter gallery mode       | Return to the live viewfinder |

The button uses `INPUT_PULLUP`, meaning the GPIO is normally HIGH and is connected to ground when the button is pressed.

The firmware uses a hardware interrupt and a debounce period to detect button presses. A click is treated as a double click when the second press occurs within a 600 ms window.

## Pin Assignments

### OV5640 Camera

| Camera Signal | ESP32-S3 GPIO |
| ------------- | ------------: |
| SDA           |        GPIO 4 |
| SCL           |        GPIO 5 |
| RESET         |       GPIO 42 |
| XCLK          |       GPIO 10 |
| VSYNC         |        GPIO 7 |
| HREF/HSYNC    |        GPIO 8 |
| PCLK          |       GPIO 13 |
| DATA9         |        GPIO 9 |
| DATA8         |       GPIO 11 |
| DATA7         |       GPIO 12 |
| DATA6         |       GPIO 15 |
| DATA5         |       GPIO 17 |
| DATA4         |        GPIO 6 |
| DATA3         |       GPIO 18 |
| DATA2         |       GPIO 16 |
| PWDN          | Not connected |

The OV5640 uses an 8-bit parallel camera interface. The `esp32-camera` library labels the data pins as `D0` through `D7`, while the physical camera module uses the corresponding `DATA2` through `DATA9` signals.

### ILI9341 TFT Display

| Display Signal | ESP32-S3 GPIO |
| -------------- | ------------: |
| CS             |        GPIO 1 |
| RESET          |        GPIO 2 |
| MOSI           |       GPIO 39 |
| SCK            |       GPIO 38 |
| DC             |       GPIO 41 |
| MISO           | Not connected |

The display uses SPI communication. The display does not require MISO because the firmware only writes data to the display.

The display is configured with:

* 320 × 240 landscape orientation
* RGB565 pixel data
* Byte swapping enabled for correct color output

### microSD Card

| SD Signal | ESP32-S3 GPIO |
| --------- | ------------: |
| CS        |       GPIO 40 |
| MOSI      |       GPIO 39 |
| SCK       |       GPIO 38 |
| MISO      |       GPIO 47 |

The microSD card shares the MOSI and SCK lines with the TFT display but uses its own chip-select pin.

### Button

| Component              | ESP32-S3 GPIO |
| ---------------------- | ------------: |
| Shutter/Gallery Button |       GPIO 21 |

## Camera Configuration

The OV5640 is initialized with the largest image configuration used by the project:

```cpp
.pixel_format = PIXFORMAT_JPEG,
.frame_size = FRAMESIZE_UXGA,
.jpeg_quality = 12,
.fb_count = 2,
.grab_mode = CAMERA_GRAB_LATEST
```

The camera is initialized at UXGA because `esp_camera_init()` allocates its internal frame buffers during initialization. Changing the camera resolution later changes the sensor configuration but does not increase the size of the already allocated frame buffers.

Initializing the camera with a smaller QVGA buffer and later switching to UXGA can cause frame-buffer overflow and size-mismatch errors.

After initialization, the camera switches to QVGA for the live preview.

### Camera Modes

| Mode          |  Resolution | Format                 | Purpose                       |
| ------------- | ----------: | ---------------------- | ----------------------------- |
| Live preview  |   320 × 240 | JPEG decoded to RGB565 | TFT viewfinder                |
| Photo capture | 1600 × 1200 | JPEG                   | High-resolution image storage |

The camera uses a 20 MHz XCLK signal generated by the ESP32-S3.

## Image Processing

The camera outputs JPEG frames. The ESP32-S3 decodes each preview frame into RGB565 format before sending it to the TFT.

The live preview uses a PSRAM buffer:

```cpp
320 × 240 × 2 bytes = 153,600 bytes
```

The JPEG frame is decoded into this buffer using `jpg2rgb565()`.

The display is then updated using:

```cpp
tft.startWrite();
tft.setAddrWindow(0, 0, width, height);
tft.pushPixels(previewBuf, width * height);
tft.endWrite();
```

The camera frame buffer is returned to the camera driver after each frame to prevent memory exhaustion.

## Photo Capture

When the shutter button is pressed, the firmware:

1. Generates the next available filename
2. Changes the camera resolution to UXGA
3. Sets the JPEG quality to 10
4. Waits for the sensor to switch modes
5. Discards stale frames
6. Captures a new high-resolution JPEG frame
7. Disables the TFT using its chip-select line
8. Writes the JPEG to the microSD card
9. Returns the camera to QVGA mode
10. Waits for the camera clock and sensor configuration to stabilize
11. Flushes four transition frames
12. Resumes the live viewfinder

Images are saved using the following format:

```text
IMG_0000.JPG
IMG_0001.JPG
IMG_0002.JPG
...
```

At startup, the firmware scans the SD card and finds the highest existing image number. This prevents new images from overwriting photos after the camera is restarted.

## SD Card Storage

Captured JPEG data is stored on the microSD card in 2 KB chunks.

```cpp
static uint8_t sram_buf[2048];
```

The image data originates in PSRAM and is copied into a small SRAM buffer before being written to the SD card.

This reduces the amount of large-memory activity occurring during each SD write and provides a controlled transfer path from the camera frame buffer to the storage device.

## Shared SPI Bus

The TFT display and microSD card share the same SPI bus.

The TFT must be initialized first because `TFT_eSPI` configures the SPI hardware. The SD card is then initialized using the exact SPI instance created by the display library:

```cpp
tft.init();

SD.begin(SD_CS_PIN, tft.getSPIinstance());
```

Using a separate `SPI.begin()` call caused conflicting SPI initialization because multiple hardware configurations attempted to control the same bus.

The firmware also keeps both chip-select lines HIGH when the system starts so neither device communicates unexpectedly.

Before writing to the SD card, the TFT chip-select line is explicitly set HIGH:

```cpp
digitalWrite(TFT_CS, HIGH);
```

This prevents the display from responding to SD card traffic.

## Gallery Implementation

The gallery scans the root directory of the microSD card and stores JPEG filenames in a `std::vector<String>`.

The firmware:

* Ignores directories
* Accepts `.JPG` and `.jpg` files
* Ignores macOS metadata files beginning with `._`
* Adds a leading `/` when needed
* Sorts filenames alphabetically
* Displays the newest image first

Because filenames use zero-padded numbers, alphabetical sorting also sorts the images chronologically.

### Gallery Image Processing

Captured UXGA images are decoded at one-quarter scale:

```text
1600 × 1200 → 400 × 300
```

The 400 × 300 image is then resized to the 320 × 240 display using nearest-neighbor sampling.

The gallery uses temporary PSRAM buffers for:

* The original JPEG file
* The 400 × 300 decoded image
* The final 320 × 240 display image

Temporary buffers are released after each image is displayed.

## Power and Signal Design

The OV5640 requires multiple power rails:

| Camera Power Rail | Voltage | Purpose                 |
| ----------------- | ------: | ----------------------- |
| AVDD              |   2.8 V | Camera analog circuitry |
| DVDD              |   1.5 V | Camera digital core     |
| DOVDD             |   3.3 V | Camera digital I/O      |

The power design includes:

* LDO regulators for the 2.8 V and 1.5 V camera rails
* 10 µF/0.1µF capacitors at regulator inputs
* 10 µF/0.1µF capacitors at regulator outputs
* 10 µF/0.1µF capacitors at DOVDD
* 4.7 kΩ pull-up resistors on the camera SDA and SCL lines
* Series resistors on high-speed camera signals

The camera's PCLK signal was particularly sensitive to noise and reflections caused by breadboard wiring. A series resistor of approximately 100–120 Ω improved reliability during prototyping.

The final PCB is expected to improve signal integrity by replacing long jumper wires with controlled PCB traces.

## Software Requirements

The firmware uses:

* Arduino IDE
* ESP32 Arduino Core
* `esp32-camera`
* `TFT_eSPI`
* `SPI`
* `SD`
* `FS`
* `img_converters`
* C++ `vector`
* C++ `algorithm`

## Installation

1. Install the Arduino IDE.
2. Install the ESP32 board package.
3. Install the required libraries.
4. Configure `TFT_eSPI` for the ILI9341 display and the project pin assignments.
5. Connect the OV5640, TFT display, microSD card, and button according to the pin tables.
6. Insert a FAT-formatted microSD card.
7. Open the firmware:

```text
view_mode.ino
```

8. Select the correct ESP32-S3 board and serial port.
9. Compile and upload the firmware.
10. Open the serial monitor at:

```text
115200 baud
```

## Repository Structure

```text
ESP32-S3-Digital-Camera/
├── firmware/
│   └── view_mode.ino
├── hardware/
│   ├── schematic/
│   └── pcb/
├── documentation/
│   └── Component Descriptions.pdf
├── images/
│   ├── prototype/
│   └── sample-photos/
├── README.md
└── LICENSE
```

Update this structure to match the files in the repository.

## Development Challenges

### Camera Frame-Buffer Sizing

The camera driver allocates frame buffers during initialization. Switching from a small initialization resolution to a larger capture resolution caused frame-buffer overflow and size-mismatch errors.

The camera is now initialized at UXGA and then switched down to QVGA for the live preview.

### Resolution Switching

After returning from UXGA capture mode to QVGA preview mode, old high-resolution frames could remain in the camera queue.

The firmware waits for the sensor to stabilize and flushes four transition frames before resuming the live display.

### JPEG Decoding Errors

JPEG decoding errors were caused by a combination of:

* Unstable power
* Breadboard wiring
* Loose connections
* Signal ringing on the camera clock
* Insufficient power from a computer USB port

Using a powered USB hub and improving the camera clock signal via a stronger series resistor significantly improved reliability.

### SPI Bus Conflicts

The TFT and SD card initially used conflicting SPI initialization methods.

The issue was resolved by:

* Initializing the TFT first
* Reusing the TFT SPI instance for the SD card
* Managing each device's chip-select signal

### SD Filename Search

An earlier filename system repeatedly called `SD.exists()`, which caused long blocking operations and triggered the ESP32 watchdog timer.

The current implementation scans the SD directory once during the first capture, finds the highest image number, and increments the filename counter for future photos.

### Dynamic Memory Use

The project avoids unnecessary dynamic string allocation during photo capture.

The filename function returns a static character array instead of an Arduino `String`, reducing heap usage and improving reliability.

## PCB Status

The KiCad schematic and PCB layout have been completed.

The planned PCB integrates:

* ESP32-S3
* OV5640 FPC connector
* ILI9341 display connector
* microSD card interface
* Buck converter
* LiPo battery connection
* Shutter button connection
* Camera power regulation
* Decoupling capacitors
* Signal-conditioning components

The PCB has not yet been ordered because assembly will require soldering surface-mount components and connectors. The plan is to manufacture and assemble the board using university ECE lab equipment.

## Current Status

### Completed

* [x] ESP32-S3 firmware
* [x] OV5640 camera interface
* [x] Camera reset control
* [x] Live QVGA viewfinder
* [x] JPEG-to-RGB565 preview decoding
* [x] UXGA JPEG capture
* [x] microSD image storage
* [x] Automatic sequential filenames
* [x] Single-click shutter control
* [x] Double-click gallery mode
* [x] Image browsing
* [x] Shared TFT and SD SPI bus
* [x] PSRAM image buffering
* [x] Camera transition-frame flushing
* [x] KiCad schematic
* [x] KiCad PCB layout

### In Progress

* [ ] PCB manufacturing
* [ ] PCB assembly
* [ ] Full system testing on the PCB
* [ ] Battery-powered testing
* [ ] Improved high-resolution capture reliability

### Future Improvements

* [ ] Add a 3D-printed camera enclosure
* [ ] Add a battery charging circuit
* [ ] Add a battery-level indicator
* [ ] Improve gallery navigation
* [ ] Add image deletion
* [ ] Add capture settings
* [ ] Improve image quality and camera tuning

## Lessons Learned

This project demonstrated the importance of both software and hardware design in embedded imaging systems.

Key lessons include:

* Camera frame buffers must be sized for the largest planned image configuration.
* Changing camera settings does not automatically resize existing frame buffers.
* High-speed camera signals are sensitive to wiring length and signal reflections.
* Proper decoupling is necessary for stable camera operation.
* Power instability can corrupt image data and cause JPEG decoding failures.
* Multiple devices can share an SPI bus when they use the same SPI instance and separate chip-select signals.
* Dynamic memory allocation can cause instability in embedded systems.
* Large image buffers should be placed in PSRAM when available.
* Camera mode changes may require stale frames to be discarded.
* Directory scanning is more efficient than repeatedly checking filenames with `SD.exists()`.
* Breadboard prototypes are useful for development but can introduce power and signal-integrity problems that a custom PCB may reduce.

## License

This project is under a MIT license.
