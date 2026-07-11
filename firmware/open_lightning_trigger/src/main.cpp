#include <util/delay.h>
#include <util/delay_basic.h>
#include <avr/io.h>
#include <avr/interrupt.h>
#include <avr/sleep.h>


////////////////////////////////
// User-modifiable parameters //
////////////////////////////////


/*** Build options for debug ***/

// Normal operation. If button is held during startup, stream sensor data to UART.
#define BUILD_MODE_NORMAL       0
// Blink all LEDs with a precise 1-second period, used for clock calibration and sanity checks.
// Shutter blinks at the same time as focus to allow this mode to be used to check the camera connection.
#define BUILD_MODE_TEST_LEDS    1

// Select which version of the program to compile
#define BUILD_MODE BUILD_MODE_TEST_LEDS

// Applies only to BUILD_MODE_NORMAL - override ready LED to debug sample timing
#define TIMING_DEBUG_MODE_NONE      0 // Normal operation of ready LED
#define TIMING_DEBUG_MODE_BLINK     1 // Blink ready LED every 2^16 samples
#define TIMING_DEBUG_MODE_OVERRUN   2 // Turn on ready LED when the sample loop overruns its time budget

// Select which timing debug mode to compile
#define TIMING_DEBUG_MODE TIMING_DEBUG_MODE_NONE

/*** Timing and thresholds ***/

// Offset to the calibration value of the internal oscillator.
// An offset of 1 corresponds to a ~0.5% increase in clock speed.
// Keep this between +/-32 to avoid unexpected behavior.
// If using UART, calibrate at the supply voltage used when connected to UART.
#define OSCILLATOR_CALIBRATION_OFFSET 0

// The upper limit of the timer which controls sample timing
// This value is set by trial and error to get a ~18 kHz sample rate, slow enough to prevent timing overruns
#define SAMPLE_TIMER_LIMIT 40

// Timing stuff - multiply these values by 256/(sample rate) = ~14.2 ms to get actual times
// Button debouncing - time to wait after button release before registering it
#define BUTTON_DEBOUNCE_PERIOD 4 // ~50 ms - allows for 8 presses/second at 50% duty cycle
// Length of a button press to count as a long press
#define BUTTON_LONG_PRESS_PERIOD 53 // ~750 ms
// Time for which to retain a peak brightness reading on the level LEDs after it has occurred
#define DISPLAY_LEVEL_HOLD_PERIOD 70 // ~1000 ms
// Length of a trigger pulse sent to the camera
#define TRIGGER_HOLD_PERIOD 14 // ~200 ms
// Time to wait between the start of one trigger pulse and the start of the next - must be greater than TRIGGER_HOLD_PERIOD
#define TRIGGER_COOLDOWN_PERIOD 28 // ~400 ms
// Time for which to display the chosen brightness threshold after pressing a button to change it
#define DISPLAY_THRESHOLD_PERIOD 106 // ~1500 ms

// Minimum values of the highpassed sensor signal to activate each level LED
#define LEVEL_THRESH_1 80
#define LEVEL_THRESH_2 120
#define LEVEL_THRESH_3 180
#define LEVEL_THRESH_4 270
#define LEVEL_THRESH_5 405

/*** Pin definitions ***/

// Sensor: PA0 (+) and PA1 (-)
#define PORT_LEVEL_LEDS A
#define PIN_LEVEL_LED_1 6
#define PIN_LEVEL_LED_2 5
#define PIN_LEVEL_LED_3 4
#define PIN_LEVEL_LED_4 3
#define PIN_LEVEL_LED_5 2

#define PORT_UART       A
#define PIN_UART        5

#define PORT_READY_LED  A
#define PIN_READY_LED   7

#define PORT_FOCUS      B
#define PIN_FOCUS       0

#define PORT_SHUTTER    B
#define PIN_SHUTTER     1

#define PORT_BUTTON     B
#define PIN_BUTTON      2


///////////////////////////////
// Hardcoded utility defines //
///////////////////////////////


#define LEVEL_LEDS_1 (               _BV(PIN_LEVEL_LED_1))
#define LEVEL_LEDS_2 (LEVEL_LEDS_1 | _BV(PIN_LEVEL_LED_2))
#define LEVEL_LEDS_3 (LEVEL_LEDS_2 | _BV(PIN_LEVEL_LED_3))
#define LEVEL_LEDS_4 (LEVEL_LEDS_3 | _BV(PIN_LEVEL_LED_4))
#define LEVEL_LEDS_5 (LEVEL_LEDS_4 | _BV(PIN_LEVEL_LED_5))

#define _DDR(x)     DDR##x
#define _PORT(x)    PORT##x
#define _PIN(x)     PIN##x
#define DDR(x)      _DDR(x)
#define PORT(x)     _PORT(x)
#define PIN(x)      _PIN(x)

#define GPIO_WRITE(port, pin, value)    \
    do {                                \
        if (value)                      \
            PORT(port) |= _BV(pin);     \
        else                            \
            PORT(port) &= ~_BV(pin);    \
    } while (0)


/////////////////
// Digital I/O //
/////////////////


void set_level_leds(uint8_t num) {
    uint8_t on = 0;
    switch (num) {
        case 0: on = 0;            break;
        case 1: on = LEVEL_LEDS_1; break;
        case 2: on = LEVEL_LEDS_2; break;
        case 3: on = LEVEL_LEDS_3; break;
        case 4: on = LEVEL_LEDS_4; break;
        case 5: on = LEVEL_LEDS_5; break;
    }

    PORT(PORT_LEVEL_LEDS) = (PORT(PORT_LEVEL_LEDS) & ~LEVEL_LEDS_5) | on;
}


void set_level_leds_single(uint8_t num) {
    uint8_t on = 0;
    switch (num) {
        case 0: on = 0;                    break;
        case 1: on = _BV(PIN_LEVEL_LED_1); break;
        case 2: on = _BV(PIN_LEVEL_LED_2); break;
        case 3: on = _BV(PIN_LEVEL_LED_3); break;
        case 4: on = _BV(PIN_LEVEL_LED_4); break;
        case 5: on = _BV(PIN_LEVEL_LED_5); break;
    }

    PORT(PORT_LEVEL_LEDS) = (PORT(PORT_LEVEL_LEDS) & ~LEVEL_LEDS_5) | on;
}


inline void set_ready_led(bool on) {
    GPIO_WRITE(PORT_READY_LED, PIN_READY_LED, on);
}


inline void set_focus(bool on) {
    GPIO_WRITE(PORT_FOCUS, PIN_FOCUS, on);
}


inline void set_shutter(bool on) {
    GPIO_WRITE(PORT_SHUTTER, PIN_SHUTTER, on);
}


inline bool read_button_raw() {
    return (PIN(PORT_BUTTON) & _BV(PIN_BUTTON)) == 0;
}


int8_t process_button_event(bool buttonInput) {
    static uint8_t debounceCounter = 0;
    static uint8_t pressedCounter = 0;
    static int8_t longPressedCounter = 0;

    bool isPressed = false;
    if (buttonInput) {
        debounceCounter = BUTTON_DEBOUNCE_PERIOD;
        isPressed = true;
    } else if (debounceCounter > 0) {
        debounceCounter--;
        isPressed = true;
    }

    int8_t buttonEvent = -1; // no event
    if (isPressed) {
        if (pressedCounter == 0) {
            pressedCounter = BUTTON_LONG_PRESS_PERIOD;
            buttonEvent = longPressedCounter;
            longPressedCounter++;
        } else {
            pressedCounter--;
        }
    } else {
        pressedCounter = 0;
        longPressedCounter = 0;
    }

    return buttonEvent;
}


/////////////////////
// Sensor handling //
/////////////////////


volatile int16_t sensorVal = 404; // should never read this value

ISR(ADC_vect) {
    // ADCL must be read first per the datasheet
    // Use unsigned types to ensure no shifting weirdness
    uint16_t n = ADCL;
    n |= ADCH << 8;
    // Sign-extend from 10 to 16 bits
    if (n & 0x0200) { // check for negative n (10 bit sign bit)
        n |= 0xFC00; // upper 6 bits
    }
    sensorVal = (int16_t)n;
}


uint16_t sampleCounter = 0;

inline int16_t read_sensor() {
    // Enter noise reduction sleep - automatically triggers the ADC
    set_sleep_mode(SLEEP_MODE_ADC);
    sleep_enable();
    sleep_cpu();
    // sleep happens here, then the ADC ISR
    sleep_disable(); // good practice
    sampleCounter++;
    return sensorVal;
}


inline int16_t read_sensor_lowpass() {
    static int32_t lowpass = 0;

    int16_t sample = read_sensor();
    // 8 fixed bits; lowpass = lowpass * 255/256 + sample * 1/256
    // Decay time: (255/256)^n = e^-1 or n = -1/ln(255/256) = 255 samples
    // At a 16 kHz sample rate, the cutoff frequency = 1/(2*pi*T) = fs/(2*pi*n)
    // = 16000/(2*pi*255) = 10 Hz
    lowpass = lowpass - (lowpass >> 8) + sample;
    sample -= lowpass >> 8;
    return sample;
}


///////////
// Debug //
///////////


void test_leds() {
    // Reconfigure timer to count seconds accurately
    // CTC mode - count from 0 to OCRA, setting bit OCF0A in TIFR0 on rollover to 0
    // TIFR0 is cleared by writing a logic 1 to it
    TCCR0A = _BV(WGM01);
    // Start counter with 1/256 clock prescaling
    TCCR0B = _BV(CS02);
    // Counter overflows with a frequency of 8MHz/(prescaler*250) = 125 Hz
    // Upper bound is inclusive, so 249 is used instead of 250.
    OCR0A = 249;

    uint8_t cycle = 0;
    while (true) {
        for (uint8_t i = 0; i < 125; i++) {
            if (read_button_raw()) {
                set_ready_led(true);
                set_focus(true);
                set_shutter(true);
                set_level_leds(5);
            } else {
                set_ready_led(false);
                set_focus(false);
                set_shutter(false);
                set_level_leds(0);
                if (cycle < 5) {
                    set_level_leds_single(cycle+1);
                } else if (cycle == 5) {
                    set_ready_led(true);
                } else if (cycle == 6) {
                    set_focus(true);
                } else if (cycle == 7) {
                    set_shutter(true);
                }
            }
            while (!(TIFR0 & _BV(OCF0A))); // wait for next sample period
            TIFR0 |= _BV(OCF0A); // clear counter flag by setting to 1 (!?)
        }

        cycle = (cycle + 1) % 8;
    }
}


// transmits at 16 cycles/bit, or 500k baud at 8 MHz clock
void uart_tx(uint8_t data) {
    uint8_t oldSreg = SREG;
    cli(); // disable interrupts if enabled

    uint8_t portCopy = PORTA; // PORT(PORT_UART);

    // 10 bits: 1 d7 d6 d5 d4 d3 d2 d1 d0 0
    // transmitted LSB first
    uint16_t packet = (1 << 9) | ((uint16_t)data << 1);
    uint8_t i = 10;

    asm volatile (
        "tx_loop:\n\t"
        "bst %[packet], 0\n\t" // get bit 0 from data
        "bld %[portCopy], %[pin]\n\t" // set bit in output
        "out %[port], %[portCopy]\n\t" // write output
        "lsr %B[packet]\n\t" // shift data right
        "ror %A[packet]\n\t"
        "dec %[i]\n\t" // decrement loop counter
        // 8 cycle delay
        "nop\n\t" "nop\n\t" "nop\n\t" "nop\n\t" "nop\n\t" "nop\n\t" "nop\n\t" "nop\n\t"
        "brne tx_loop\n\t" // loop - 2 cycles on loop, 1 cycle on continue

        : [portCopy] "+r" (portCopy),
          [packet] "+r" (packet),
          [i] "+r" (i) // outputs (inputs that are modified)
        : [port] "I" (_SFR_IO_ADDR(PORTA)), // PORT(PORT_UART)
          [pin]  "I" (PIN_UART) // pure inputs
        : "cc" // clobber list
    );

    SREG |= oldSreg & _BV(SREG_I); // restore previous interrupt state
}


// Writes 10-bit integer samples and button states to serial as mostly-printable
// 2-byte pairs. Bit 6 indicates byte alignment. The ready LED toggles every 10k
// samples as a way of indicating the sample rate, although the actual
// achievable sample rate is much higher as UART transmits are relatively slow.
void test_sensor() {
    set_level_leds(0);
    set_focus(false);
    set_shutter(true);
    bool led_state = false;

    while (true) {
        // Blink every 2^16 samples to indicate sample rate
        if (sampleCounter == 0) {
            led_state = !led_state;
            set_ready_led(led_state);
        }

        bool buttonState = read_button_raw();
        int16_t sample = read_sensor_lowpass();
        uint8_t upper = 0b00100000 |                      ((sample >> 5) & 0b11111);
        uint8_t lower = 0b01000000 | (buttonState << 5) | (sample        & 0b11111);
        uart_tx(upper);
        uart_tx(lower);
    }
}


///////////////////////////////
// Initialization procedures //
///////////////////////////////


void initialize() {
    // Increase clock speed
    CLKPR = _BV(CLKPCE); // enable change
    CLKPR = 0; // set prescaler to 1 (8 MHz)

    OSCCAL += OSCILLATOR_CALIBRATION_OFFSET; // calibrate internal oscillator
    _delay_ms(100); // wait for clock to stabilize

    // Configure outputs
    DDR(PORT_READY_LED)     |= _BV(PIN_READY_LED);
    DDR(PORT_LEVEL_LEDS)    |= LEVEL_LEDS_5;
    DDR(PORT_FOCUS)         |= _BV(PIN_FOCUS);
    DDR(PORT_SHUTTER)       |= _BV(PIN_SHUTTER);
    // Input pullup
    PORT(PORT_BUTTON)       |= _BV(PIN_BUTTON);

    /*** Configure Timer/Counter0 to control sample timing ***/
    // Note that the timer is stopped during ADC reads, so it only counts the time between reads.
    OCR0A = SAMPLE_TIMER_LIMIT;
    // CTC mode - count from 0 to OCRA, setting bit OCF0A in TIFR0 on rollover to 0
    // TIFR0 is cleared by writing a logic 1 to it (what!?)
    TCCR0A |= _BV(WGM01);
    TCCR0B |= _BV(CS01); // Start counter with 1/8 clock prescaling

    /*** Configure the ADC ***/
    // Enable ADC in power reduction register
    PRR &= ~_BV(PRADC);
    // REFS[1:0] = 10 (use internal 1.1v reference)
    // MUX[5:0] = 101001 [read 20*(PA1 - PA0)]
    // ADMUX |= _BV(REFS1) | 0b101000;
    ADMUX |= _BV(REFS1) | 0b101001;
    // Enable bipolar input - reads values from -512 to 511
    ADCSRB |= _BV(7); // Set BIN - "BIN" has a name conflict!
    // Enable ADC and ADC interrupt
    // Clock prescaler (lower 3 bits) = 3 for a clock reduction of 1/(2^3) = 1/8 -> 1 MHz
    // Maximum recommended ADC clock is 1 MHz
    ADCSRA |= _BV(ADEN) | _BV(ADIE) | 0b011;

    // Enable global interrupts
    sei();
}


////////////////////////
// Core functionality //
////////////////////////


// target freq. is ~16 kHz or higher
// only sampling and set_level_leds: 22.8 kHz
// denoise using minimum of previous levels: 22.8 kHz
// lowpass and denoise: 21.1 kHz
// lowpass, denoise, loop-based level hold @ 20000: 16.8 kHz
// lowpass, denoise, loop-based level hold @ 255: 17.4 kHz

uint8_t read_sensor_level() {
    static uint8_t prevRawLevel1 = 0, prevRawLevel2 = 0;

    int16_t sample = read_sensor_lowpass();

    uint8_t rawLevel = 0;
    if      (sample > LEVEL_THRESH_5) rawLevel = 5;
    else if (sample > LEVEL_THRESH_4) rawLevel = 4;
    else if (sample > LEVEL_THRESH_3) rawLevel = 3;
    else if (sample > LEVEL_THRESH_2) rawLevel = 2;
    else if (sample > LEVEL_THRESH_1) rawLevel = 1;

    // Find minimum of three previous levels (filter out noise peaks)
    uint8_t level = rawLevel;
    if (prevRawLevel1 < level) level = prevRawLevel1;
    if (prevRawLevel2 < level) level = prevRawLevel2;
    prevRawLevel2 = prevRawLevel1;
    prevRawLevel1 = rawLevel;

    return level;
}


// Retains peaks on level display for ~1s for better visibility
uint8_t get_display_level(uint8_t level) {
    static uint8_t displayLevelCounters[5] = {0, 0, 0, 0, 0};

    if (level > 0) {
        displayLevelCounters[level-1] = DISPLAY_LEVEL_HOLD_PERIOD;
    }
    uint8_t displayLevel = 0;
    for (uint8_t i = 0; i < 5; i++) {
        if (displayLevelCounters[i] > 0) {
            displayLevelCounters[i]--;
            displayLevel = i + 1;
        }
    }

    return displayLevel;
}


void main_loop() {
    #if TIMING_DEBUG_MODE == TIMING_DEBUG_MODE_BLINK
        bool debugBlinkState = false;
    #endif

    bool buttonPressedThisCycle = false;
    uint8_t maxLevelThisCycle = 0;
    uint8_t thresholdLevel = 5;
    uint8_t displayThresholdCountdown = 0;
    uint8_t triggerHold = 0;
    uint8_t triggerCooldown = 0;
    bool alwaysHoldFocus = false;

    while (true) {
        // Tasks to execute with every sample:
        // read button, read sample, trigger shutter if necessary
        if (read_button_raw()) {
            buttonPressedThisCycle = true;
        }
        // We have to immediately disable triggering if the button is pressed,
        // or was pressed recently, as for whatever reason the button spikes the ADC.
        bool ready = !buttonPressedThisCycle && (displayThresholdCountdown == 0) && (triggerCooldown == 0);

        uint8_t level = read_sensor_level();
        if (level > maxLevelThisCycle) {
            maxLevelThisCycle = level;
        }
        if (ready && level >= thresholdLevel) {
            set_focus(true);
            set_shutter(true);
            triggerHold = TRIGGER_HOLD_PERIOD; // shutter is triggered for ~200 ms
            triggerCooldown = TRIGGER_COOLDOWN_PERIOD; // shutter can re-trigger ~400 ms after *start* of first trigger
        }

        // The various required actions here take too long to execute with each
        // sample. Therefore we distribute them across a 256-sample cycle.
        uint8_t cycle = sampleCounter & 0xFF;
        if (cycle == 0) { // 0: check button status
            int8_t buttonEvent = process_button_event(buttonPressedThisCycle);
            buttonPressedThisCycle = false;

            if (buttonEvent == 0) {
                if (displayThresholdCountdown > 0) {
                    thresholdLevel = thresholdLevel >= 5 ? 1 : thresholdLevel + 1;
                }
                // show current threshold on LEDs for ~1.5 s after button press
                displayThresholdCountdown = DISPLAY_THRESHOLD_PERIOD;
            } else if (buttonEvent > 0) {
                if (buttonEvent == 1) {
                    alwaysHoldFocus = !alwaysHoldFocus;
                    set_focus(alwaysHoldFocus);
                } else if (buttonEvent == 8) {
                    return; // Exit - starts sensor test
                }
                displayThresholdCountdown = DISPLAY_THRESHOLD_PERIOD;
            } else if (displayThresholdCountdown > 0) { // no button event
                displayThresholdCountdown--;
            }
        } else if (cycle == 10) { // 10: update LEDs
            // based on maximum observed level for the last cycle
            uint8_t displayLevel = get_display_level(maxLevelThisCycle);
            maxLevelThisCycle = 0;

            if (displayThresholdCountdown == 0) {
                set_level_leds(displayLevel);
            } else {
                set_level_leds_single(thresholdLevel);
            }
            #if TIMING_DEBUG_MODE == TIMING_DEBUG_MODE_NONE
                set_ready_led(ready);
            #endif
        } else if (cycle == 20) { // 20: release trigger etc.
            if (triggerCooldown > 0) {
                triggerCooldown--;
                if (triggerHold > 0) {
                    triggerHold--;
                    if (triggerHold == 0) {
                        set_shutter(false);
                        set_focus(alwaysHoldFocus);
                    }
                }
            }
        }

        #if TIMING_DEBUG_MODE == TIMING_DEBUG_MODE_NONE
            // do nothing
        #elif TIMING_DEBUG_MODE == TIMING_DEBUG_MODE_BLINK
            if (sampleCounter == 0) {
                debugBlinkState = !debugBlinkState;
                set_ready_led(debugBlinkState);
            }
        #elif TIMING_DEBUG_MODE == TIMING_DEBUG_MODE_OVERRUN
            set_ready_led(TIFR0 & _BV(OCF0A));
        #else
            #error "TIMING_DEBUG_MODE is invalid"
        #endif
        while (!(TIFR0 & _BV(OCF0A))); // wait for next sample period
        TIFR0 |= _BV(OCF0A); // clear counter flag by setting to 1 (!?)
    }
}


int main() {
    initialize();

    #if BUILD_MODE == BUILD_MODE_NORMAL
        main_loop();
        test_sensor();
    #elif BUILD_MODE == BUILD_MODE_TEST_LEDS
        test_leds();
    #else
        #error "BUILD_MODE is invalid"
    #endif
}
