# 참고 자료

## 1. ESP32 (지금 필요)

| 문서 | 용도 | 링크 |
| --- | --- | --- |
| ESP32 Series Datasheet | 칩 사양, 핀 기능, 전기적 특성 (STM32의 DS) | https://www.espressif.com/sites/default/files/documentation/esp32_datasheet_en.pdf |
| ESP32 Technical Reference Manual | 레지스터, 주변장치 동작 (STM32의 RM) | https://www.espressif.com/sites/default/files/documentation/esp32_technical_reference_manual_en.pdf |
| ESP32-WROOM-32E Datasheet | 모듈 핀, 크기, 안테나 영역 | https://documentation.espressif.com/esp32-wroom-32e_esp32-wroom-32ue_datasheet_en.pdf |
| ESP32-DevKitC V4 User Guide | 보드 핀 배치, 전원, 버튼 (STM32의 UM) | https://docs.espressif.com/projects/esp-idf/en/latest/esp32/hw-reference/esp32/get-started-devkitc.html |
| ESP-IDF Programming Guide | 설치, 드라이버 API (UART, GPIO, ADC, Wi-Fi, MQTT) | https://docs.espressif.com/projects/esp-idf/en/latest/esp32/ |
| ESP32 Series SoC Errata | 칩의 알려진 버그 | https://www.espressif.com/sites/default/files/documentation/esp32_errata_en.pdf |
| 하이제니스 보드 회로도 · STEP | 산 보드의 실제 회로, PCB · 케이스 설계용 | https://github.com/dong-higenis/HS-ESP32-DevkitC-V4-USB-C |
| CP210x USB 드라이버 | 포트가 안 잡힐 때 | Silicon Labs 공식 사이트 "CP210x VCP Drivers" |

## 2. mmWave 레이더 HLK-LD2410C
| 문서 | 용도 | 링크 |
| --- | --- | --- |
| User Manual V1.00 (Hi-Link, 2022-11-07) | 핀, 설치, 감지 범위, 케이스 설계 | https://naylampmechatronics.com/img/cms/001080/HLK-LD2410C_datasheet.pdf |
| Serial Communication Protocol V1.00 (Hi-Link, 2022-11-07) | UART 프레임, 설정 명령 | https://naylampmechatronics.com/img/cms/001080/Protocolo_comunicacion_serial_LD2410C.pdf |

## 3. 나머지 센서 (12월 둘째 주까지)

| 부품 | 문서 | 꼭 볼 부분 |
| --- | --- | --- |
| HC-SR501 (PIR) | 모듈 데이터시트 | 감도 · 유지 시간 조절 나사, 반복/단일 트리거 점퍼 |
| DHT22 (AM2302) | Aosong 데이터시트 | 단선 통신 타이밍 (마이크로초 단위), 측정 간격 2초 |
| MQ-135 | Winsen 또는 Hanwei 데이터시트 | 예열 시간, 감도 곡선, 부하 저항 |

## 4. 서버 · 앱 (1월)

| 주제 | 문서 |
| --- | --- |
| MQTT 브로커 | Mosquitto 공식 문서 |
| 푸시 알림 | Firebase Cloud Messaging 문서 |
| 데이터 동기화 | Firebase Firestore 문서 |

## 5. PCB (12월 말 ~ 1월)

| 주제 | 문서 |
| --- | --- |
| 회로도 · PCB 설계 | KiCad 공식 문서 |
| 제작 규격 | JLCPCB 설계 규칙 (최소 선폭, 구멍 크기) |
| 레이더 케이스 | LD2410C User Manual 8장 Radome design guidelines |