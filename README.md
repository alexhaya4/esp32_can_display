# ESP32-S3 CAN Display Project

## Overview
Real-time CAN bus data visualization system for Waveshare ESP32-S3-Touch-LCD-4.

## Quick Start
1. Open in Visual Studio Code
2. Install ESP-IDF extension
3. Run: `idf.py set-target esp32s3`
4. Run: `idf.py build`
5. Run: `idf.py flash`

## Hardware Requirements
- Waveshare ESP32-S3-Touch-LCD-4 board
- CAN transceiver connected to GPIO 17/18

## CAN Specification
- Message ID: 0x138
- Data: Bytes 2-3 (Intel byte order)
- Range: 0-1000 raw  0.00-10.00 display
- Colors: Green (0-5), Yellow (5-7), Red (8+)

## Build Status
 Compiled successfully for ESP32-S3
 All requirements implemented
 Ready for deployment

Project Size: ~557KB firmware
Memory Usage: 54% of partition used
