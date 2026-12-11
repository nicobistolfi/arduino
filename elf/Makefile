# Shortcuts for the elf main board (this folder) and the legs board (../elf-legs).
#
#   make flash          compile and upload the main board, then open its serial monitor
#   make upload         compile and upload only
#   make monitor        serial monitor (the board's log: PIR, state changes, audio, legs)
#   make mqtt           live view of every MQTT event on elf/# (broker login read from secrets.h)
#   make audio-stop     send the stop cue on elf/audio to trigger the Santa projector
#   make legs-flash     same as flash, for the legs board
#   make legs-monitor   serial monitor of the legs board
#   make ports          list serial ports
#
# Variables (override on the command line, e.g. `make flash PORT=/dev/cu.usbserial-1410`):
#   PORT        main board's serial port   (default: the first /dev/cu.usbserial-*)
#   LEGS_PORT   legs board's serial port   (default: the first one that isn't PORT, else PORT)
#   MQTT_ARGS   passed to mqtt-monitor.sh, e.g. `make mqtt MQTT_ARGS="-n elf/state elf/kick"`
#               (-n hides retained messages; the default topic filter is elf/#)
#
# With both boards plugged in, check `make ports` and set PORT / LEGS_PORT so each goes to the right one.
# Serial monitors use dtr=off,rts=off: with the defaults, the CP2102's reset lines hold the ESP32 in reset.
# Quit a monitor with Ctrl+C.

SHELL := /bin/bash

PORTS     := $(sort $(wildcard /dev/cu.usbserial-*))
PORT      ?= $(firstword $(PORTS))
LEGS_PORT ?= $(or $(firstword $(filter-out $(PORT),$(PORTS))),$(PORT))
MQTT_ARGS ?=

# arduino-cli doesn't find the DFPlayer library on this machine by itself, so point at it.
DFPLAYER_LIB ?= $(HOME)/Documents/Arduino/libraries/DFRobotDFPlayerMini
LIB_FLAG     := $(if $(wildcard $(DFPLAYER_LIB)/DFRobotDFPlayerMini.h),--library $(DFPLAYER_LIB),)

MONITOR := baudrate=115200,dtr=off,rts=off

.PHONY: help flash upload monitor mqtt audio-stop legs-flash legs-upload legs-monitor ports check-port check-legs-port check-secrets

help:
	@sed -n '3,21p' Makefile | sed 's/^# \{0,1\}//'

ports:
	@arduino-cli board list

check-port:
	@test -n "$(PORT)" || { echo "No /dev/cu.usbserial-* port found: plug the main board in, or run make PORT=/dev/cu.xxx"; exit 1; }

check-legs-port:
	@test -n "$(LEGS_PORT)" || { echo "No /dev/cu.usbserial-* port found: plug the legs board in, or run make LEGS_PORT=/dev/cu.xxx"; exit 1; }

check-secrets:
	@test -f secrets.h || { echo "Missing secrets.h: cp secrets.example.h secrets.h and fill it in"; exit 1; }

# ---- main board

upload: check-port check-secrets
	arduino-cli compile -u -p $(PORT) $(LIB_FLAG)

flash: upload
	@echo "Uploaded. Opening the monitor on $(PORT) (Ctrl+C to quit)..."
	arduino-cli monitor -p $(PORT) -c $(MONITOR)

monitor: check-port
	arduino-cli monitor -p $(PORT) -c $(MONITOR)

mqtt: check-secrets
	./mqtt-monitor.sh $(MQTT_ARGS)

audio-stop: check-secrets
	@bash ./audio-stop.sh

# ---- legs board

legs-upload: check-legs-port
	cd ../elf-legs && arduino-cli compile -u -p $(LEGS_PORT)

legs-flash: legs-upload
	@echo "Uploaded. Opening the monitor on $(LEGS_PORT) (Ctrl+C to quit)..."
	arduino-cli monitor -p $(LEGS_PORT) -c $(MONITOR)

legs-monitor: check-legs-port
	arduino-cli monitor -p $(LEGS_PORT) -c $(MONITOR)
