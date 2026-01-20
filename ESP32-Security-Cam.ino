 #include <WiFi.h>
#include "esp_camera.h"
#include "esp_http_server.h"


// WiFi info
const char* ssid = "";
const char* password = "";

// HTTP server info
httpd_handle_t server = NULL;
bool serverRunning = false;

// Camera Config
camera_config_t config;


// AI Thinker ESP32-CAM pin map
#define PWDN_GPIO_NUM 32
#define RESET_GPIO_NUM -1
#define XCLK_GPIO_NUM 0
#define SIOD_GPIO_NUM 26
#define SIOC_GPIO_NUM 27

#define Y9_GPIO_NUM 35
#define Y8_GPIO_NUM 34
#define Y7_GPIO_NUM 39
#define Y6_GPIO_NUM 36
#define Y5_GPIO_NUM 21
#define Y4_GPIO_NUM 19
#define Y3_GPIO_NUM 18
#define Y2_GPIO_NUM 5
#define VSYNC_GPIO_NUM 25
#define HREF_GPIO_NUM 23
#define PCLK_GPIO_NUM 22


void initializeCamera(){
  /*
  Initialize Camera pins, settings, etc
  */


  // Camera init
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = Y2_GPIO_NUM;
  config.pin_d1 = Y3_GPIO_NUM;
  config.pin_d2 = Y4_GPIO_NUM;
  config.pin_d3 = Y5_GPIO_NUM;
  config.pin_d4 = Y6_GPIO_NUM;
  config.pin_d5 = Y7_GPIO_NUM;
  config.pin_d6 = Y8_GPIO_NUM;
  config.pin_d7 = Y9_GPIO_NUM;
  config.pin_xclk = XCLK_GPIO_NUM;
  config.pin_pclk = PCLK_GPIO_NUM;
  config.pin_vsync = VSYNC_GPIO_NUM;
  config.pin_href = HREF_GPIO_NUM;
  config.pin_sscb_sda = SIOD_GPIO_NUM;
  config.pin_sscb_scl = SIOC_GPIO_NUM;
  config.pin_pwdn = PWDN_GPIO_NUM;
  config.pin_reset = RESET_GPIO_NUM;

  config.xclk_freq_hz = 20000000;  
  config.pixel_format = PIXFORMAT_JPEG;
  
  //config.frame_size = FRAMESIZE_QVGA; // low
  //config.frame_size = FRAMESIZE_SVGA; // medium
  config.frame_size = FRAMESIZE_XGA;  // high
  config.jpeg_quality = 20;
  config.fb_count = 1;


  if (esp_camera_init(&config) != ESP_OK) {
    Serial.println("Camera init failed");
    while (true)
      ;
  }

  sensor_t *s = esp_camera_sensor_get();
  
  // Enable auto exposure
  s->set_exposure_ctrl(s, 1);
  s->set_aec2(s, 1);

  
  // Enable auto white balance
  s->set_whitebal(s, 4);                    // 0=auto, 1=sunny, 2=cloudy, 3=office, 4=home
  s->set_gainceiling(s, (gainceiling_t)3);  // reduce overexposure if green
  s->set_awb_gain(s, 1);                    // enable/disable AWB gain correction
  
  // Optional: tweak manually if needed
  s->set_brightness(s, 2);  // -2..2
  s->set_contrast(s, -1);    // -2..2
  s->set_saturation(s, 1);  // -2..2

}

void WiFiEvent(WiFiEvent_t event) {
  /*
  Handles events related to WiFi
  */
  switch (event) {

    case ARDUINO_EVENT_WIFI_STA_GOT_IP: // connected to wifi
      Serial.print("WiFi connected, IP: ");
      Serial.println(WiFi.localIP());

      if (!serverRunning) {
        startCameraServer();
        serverRunning = true;
      }
      break;

    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: // disconnected from wifi
      Serial.println("WiFi disconnected");

      serverRunning = false;
      // optional: stop server cleanly
      if (server != NULL) {
        httpd_stop(server);
        server = NULL;
      }
      break;

    default:
      Serial.print("WiFi event: ");
      Serial.println(event);
      break;
  }
}// end of WiFiEvent

void setup() {
  /*
  Initialize system, start wifi, etc
  */
  
  Serial.begin(115200);

  // Camera Setup
  initializeCamera();

  // Wi-Fi setup
  WiFi.onEvent(WiFiEvent);
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);

  Serial.println("WiFi started (non-blocking)");
}// end of setup


void loop() {
  // loop is empty for this example
}// end of loop



static esp_err_t capture_handler(httpd_req_t *req) {
  /* 
  Take Photo
  Create response with headers
  Send Headers + Bytes
  */

  Serial.println("Image requested!");

  // get photo pointer from fb, if not there return with failure
  camera_fb_t *fb = esp_camera_fb_get();
 
  esp_camera_fb_return(fb);  // return old frame if you have one
  fb = esp_camera_fb_get();  // throwaway pic to try to remove green
 
  delay(500);
 
  esp_camera_fb_return(fb);  // return throwaway
  fb = esp_camera_fb_get();  // grab a fresh frame immediately 
 
  if (!fb) {
    httpd_resp_send_500(req);
    return ESP_FAIL;
  }

  // set header for Content-Type: image/jpeg
  httpd_resp_set_type(req, "image/jpeg");

  // set header for Content-Length
  char len_str[16];
  sprintf(len_str, "%u", fb->len);
  httpd_resp_set_hdr(req, "Content-Length", len_str);
  //httpd_resp_set_hdr(req, "Content-Length", (char *)fb->len);
  
  // set header for display and name
  //httpd_resp_set_hdr(req, "Content-Disposition", "inline; filename=capture.jpg");

  Serial.println("Headers set!");

  // send response to request with fb->buf pointer to image and fb->len number of bytes to send
  // 
  // HTTP server performs the following
  // write headers
  // stream bytes of data
  // close response
  Serial.println("Attempting http response");
  esp_err_t res = httpd_resp_send(req, (const char *)fb->buf, fb->len);  
  Serial.println("HTTP Response success!");

  //give some time before deleting frame buffer
  delay(1000);

  // free frame buffer for camera
  esp_camera_fb_return(fb);

  // return status
  return res;
}// end of capture_handler


void startCameraServer() {
  /*
  Create HTTP server config with default values & port 2080
  Define /capture endpoint
  Start HTTP server
  */
  
  // Default HTTP server config
  httpd_config_t config = HTTPD_DEFAULT_CONFIG();
  config.stack_size = 8192;
  config.recv_wait_timeout = 10;
  config.send_wait_timeout = 10;
  config.server_port = 2080;  // Use port 2080 instead of default 80

  // Define the /capture endpoint
  httpd_uri_t capture_uri = {
    .uri = "/capture",
    .method = HTTP_GET,
    .handler = capture_handler,
    .user_ctx = NULL
  };

  //httpd_handle_t server = NULL;

  if (httpd_start(&server, &config) == ESP_OK) {
    Serial.println("HTTP server started on port 2080");
    httpd_register_uri_handler(server, &capture_uri);
  } else {
    Serial.println("HTTP server failed to start");
  }
}// end of startCameraServer
