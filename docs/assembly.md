# Assembly and Programming Guide

## Tools and materials

This project requires at least the following:

- A compatible camera
- An Arduino or dedicated microcontroller programmer
- A 3D printer
- Both SMD and through-hole soldering supplies
- PCBs and components, as listed in the following two sections. 

## Ordering PCBs

PCBs can be ordered from JLCPCB, PCBWay, etc. using standard manufacturing options.
Gerber files are found in `hardware/open_lightning_trigger/manufacturing`.
**Note that the enclosure is designed for a 1.6 mm board thickness.**

## Ordering components

A bill of materials, including Digikey part numbers, is found in the `hardware` folder.
Part numbers are not given for passives as they are generic 0805 parts.
You will also need standard 2.54 mm-pitch pin headers for the ICSP header.

If you are making your own cable, you will need 2.5 mm plugs (Digikey part 102-4750-ND) and some wires or cable to use.
Heat-shrink tubing is also recommended to cover the ends of the plugs.
See the "Custom cables" section.

## Enclosure

While you assemble and program the PCB, you can be 3D printing the enclosure.

STL files for the enclosure pieces and LED/sensor soldering guides, as well as the Fusion design for the enclosure, can be found in the `enclosure` folder of this repository.
You will need to print one of each STL file for this design.

PETG filament is recommended if you might be leaving the device in a hot car;
otherwise PLA is acceptable.
You may want to increase the wall count in your slicer to avoid printing tiny bits of infill.

Parts should be printed as follows:

- `olt_led_guide.stl` **(LED soldering guide)** and `olt_sensor_guide.stl` **(Sensor soldering guide):** Rotate both so the slots are facing the build plate.
ℹ️ *Print these first, as you need them for assembly!*
- `olt_top.stl` **(Top enclosure piece):** Rotate upside down and use "Lay Flat" in Cura or the equivalent tool in your slicer to align the top surface with the build plate.
No supports are needed.
- `olt_bottom.stl` **(Bottom enclosure piece):** Requires supports in the battery cover area, including the rectangular slot where the battery cover clips in.
Increase the overhang angle in your slicer until only these areas are supported.
- `olt_battery_cover.stl` **(Battery cover):** Rotate upside down.
Only the small overhangs near the hotshoe mount require support.

## PCB assembly

The PCB can be assembled using the schematic and/or KiCad design files in the `hardware` folder as a reference.
Follow standard PCB assembly techniques for all components **except the LEDs and sensor**.
It is recommended to solder the SMD components first using a reflow oven, hot air, etc.
Then solder the switches, 2.5 mm jack, pushbutton, programming headers, and AAA battery holder.

The LEDs and sensor are soldered separately as their leads must be bent to align with the holes in the enclosure.
The LED and sensor guides (printed earlier) make this a bit easier.
The sensor guide is the thicker of the two.
In either case, the PCB slots into the guide, and when soldered, the LED or sensor should sit flush and square against the lip of its respective guide.
See the image below for reference.

![Soldering LEDs](images/led_guide.jpg)

Before soldering the LEDs/sensor, make sure they are (1) the correct part/color, as indicated on the schematic, (2) on the correct side of the board (the same side as the silkscreen), and (3) the correct polarity (the longer lead goes through the round pad).

Once the sensor or a row of LEDs have been soldered, the guide can be removed by sliding it sideways off the board.

## Custom cables

For Canon DSLRs, a standard 2.5 mm male-to-male audio cable works to connect the camera to the trigger.
You can either buy these online or construct one yourself using a short piece of cable, 2.5 mm plugs, and heat-shrink tubing.

If you are not using a Canon DSLR, you will likely need to construct a custom cable (possibly by deconstructing an existing remote trigger that's compatible with your specific camera model).
Note that the output section of the trigger circuit is equivalent to this diagram:

![Equivalent schematic of output](images/output_model.png)

As long as the old remote trigger relies on simple switches with a common ground terminal, it can probably be "emulated" by the lightning trigger (so long as the camera does not draw too much current).
However, you will need to determine the specific wiring scheme required by your camera.

## Programming

The firmware for this project is set up as a PlatformIO project;
however, to make the project accessible to most hobbyists, the following instructions will cover how to program the trigger via an Arduino board.
If you wish to use a dedicated programming device instead, you will need to reconfigure some options in `platformio.ini`.

### Setting up PlatformIO

Install VSCode if you haven't already.
Then, from the Extensions tab within VSCode, install the "PlatformIO IDE" extension.

Once the extension has finished installing, select **File -> Open Folder** and open the `firmware/open_lightning_trigger` folder.
After a minute, you should see several new icons appear in the bottom toolbar.
Click the checkmark labeled "PlatformIO: Build" and wait for the build to finish to confirm that PlatformIO is working correctly.

### Configuring the Arduino

Plug in your Arduino.
Open the Arduino IDE, then open the ArduinoISP sketch (under **File -> Examples -> ArduinoISP**).
Make sure the correct board and port is selected (e.g. Arduino Uno on COM5), then upload the sketch.
Take note of which serial port is being used, as this is needed later.

### Hardware connections

⚠️ **Warning: Always remove the batteries from the trigger before connecting it to the Arduino.**
The trigger is unfortunately not designed to handle 5 V and battery-level voltage simultaneously.
Connecting it as such may damage one or both boards.

⚠️ **Warning: To avoid damage to the boards, the trigger should be disconnected whenever the Arduino is being plugged in/reset.**
This is because the LED on pin 13, which blinks while the Arduino is powering up, may short to the corresponding output on the trigger.

With batteries removed and the Arduino plugged on, make the following connections between the Arduino and trigger:

Arduino pin | Trigger ICSP pin
------------|-----------------
GND         | GND
5V          | VCC
10          | RST
11          | MOSI
12          | MISO
13          | SCK

### Uploading the test program

Back in VSCode, open `platformio.ini` and change `upload_port` from COM5 to whatever port your Arduino is connected to.
Save the file and click the arrow labeled "PlatformIO: Upload" in the bottom toolbar.
This will (hopefully!) upload the blink test script to the board.

Check that the board is working correctly: all LEDs except the output enable LED should blink in a 1 second rotation.
Pressing the button should light up all LEDs simultaneously.
The output enable switch should also toggle the output enable LED.
If this is not the observed behavior, there is likely an issue with your soldering.

### Uploading the main program

You can now upload the main script.
In `src/main.cpp`, change this line:

```c
#define BUILD_MODE BUILD_MODE_TEST_LEDS
```

to this:

```c
#define BUILD_MODE BUILD_MODE_NORMAL
```

and reupload the code.
The device should now trigger in response to flashes of light (and unfortunately also mechanical bumps).
If the device is not triggering, there is probably an issue with the soldering of the analog portion of the circuit.

If the trigger is working, you can disconnect the Arduino and skip to the "Final assembly" section.
Otherwise, see below for debugging options.

### Debug modes

The firmware currently includes one hidden debug mode which allows serial logging of raw sensor values via UART.
To activate this mode, load the main program (using `BUILD_MODE_NORMAL`), then hold the button on the trigger for approximately 6 seconds.
In logging mode, the shutter LED will light and the ready LED will blink slowly.

To use the Arduino as a serial bridge, make the following connections:

- Leave GND and VCC connected to the trigger.
- Short the Arduino's RESET pin to GND to power off the Arduino microcontroller.
- Connect TX (pin 1) on the Arduino to MISO on the trigger through a 470 Ω or similar series resistor.

The trigger sends binary data through UART at 500k baud.
To read the data, run the Python script `tools/serial_debug.py` and follow the directions in the terminal.
Output data is saved as a WAV file with two channels, one for raw sensor values and one for the current state of the button.

#### Calibrating clock speed

If you are getting garbage data (many skipped bytes), there is likely a timing mismatch between the Arduino and the trigger, as the trigger does not have an accurate crystal oscillator.
To resolve this, reprogram the trigger in `BUILD_MODE_TEST_LEDS`.
Measure the exact number of seconds between blinks using a stopwatch over several cycles.
Then adjust the value of `OSCILLATOR_CALIBRATION_OFFSET` in main.cpp and reprogram until an exact 1 second blink interval is achieved.
Once you have calibrated the clock speed, reprogram the trigger in `BUILD_MODE_NORMAL` and try the serial debugger again.

## Final assembly

Insert the PCB into the bottom enclosure piece.
Make sure the sensor is properly seated in its cutout, and push the PCB down at the corners to ensure it is fully seated.

Align the top enclosure piece to the bottom piece along the edge below the LEDs.
Pivot the top down into place, making sure all LEDs are aligned with their respective holes.
Then snap the two halves together at the sensor end.

Finally, slide the battery cover into place.

You have now completed assembly!
See the README again for information on using the trigger.
