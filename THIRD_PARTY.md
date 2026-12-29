# Third-party notices

Original Watch206 changes: Apache-2.0. Existing third-party materials retain their own licensing and copyright notices.

- [Waveshare board resources / BSP](https://github.com/waveshareteam/ESP32-S3-Touch-AMOLED-2.06) — Apache-2.0; dependency versions in idf/dependencies.lock. See licenses/Waveshare-BSP.txt.
- [ESP-IDF](https://github.com/espressif/esp-idf), ESP-MQTT — Apache-2.0 and component-specific licenses; licenses/ESP-IDF.txt and ESP-MQTT-Apache-2.0.txt.
- [LVGL](https://github.com/lvgl/lvgl) — MIT; licenses/LVGL.txt. TJpgDec and stb_image carry separate notices.
- QR generation via LVGL uses Project Nayuki’s QR Code generator (MIT). See [license](licenses/QR-Nayuki.txt).
- MCPWatch upstream code in mcpwatch/upstream/ and motion module: MIT; preserve the adjacent license files and motion/LICENSE-MCPWatch. The protocol and audio integration have been adapted locally.
- [Xiaozhi ESP32](https://github.com/78/xiaozhi-esp32) — MIT; reference for MQTT implementation, licenses/Xiaozhi-MIT.txt.
- Apache NimBLE and cJSON — retain supplied licenses and notices under licenses/.
- [dr_libs](https://github.com/mackron/dr_libs/tree/dfbebc36e7a17a0f9511798c1bd77d96f0e74413) — MIT-0 option, vendor headers carry full notices.
- [Inter v4.1](https://github.com/rsms/inter/releases/tag/v4.1) by The Inter Project Authors, SIL OFL 1.1. See [ui/Inter-OFL.txt](ui/Inter-OFL.txt). Watch206 uses static LVGL bitmap subsets of Inter for digits and Latin text.
- Noto / Source Han Sans / Montserrat fonts are licensed under SIL OFL 1.1. See the adjacent licenses under ui/ and mcpwatch/.
- music/demo-cover.jpg is an original synthetic test cover, not a commercial album cover; no music recordings are distributed.

For component manager dependencies, their original license files are distributed with their respective upstream packages. This does not replace any third-party copyright or license.
- [Espruino step counter](https://github.com/espruino/Espruino/blob/master/libs/misc/stepcount.c) in b14/espruino/stepcount.c is MPL-2.0. The original file notice and license link are preserved.
