#include <stdio.h>
#include "board.h"
#include "peripherals.h"
#include "pin_mux.h"
#include "clock_config.h"
#include "fsl_debug_console.h"
#include <string.h>
#include "fsl_ftm.h"
#include "fsl_port.h"
#include "fsl_pit.h"
#include "fsl_sd.h"
#include "ff.h"
#include "diskio.h"
#include "fsl_sd_disk.h"
#include "sdmmc_config.h"
#include "fsl_sysmpu.h"

// AI DECLARATION:
// Gemini (Google) and Claude (Anthropic) was used as aid in understanding 
// coding concepts and an intial draft of inline comments with adjustments 
// made manually to the individual comments as necessary. 
//
// NOTE: Any code block that was GENERATED with AI has been marked


// *******************************************************
// DECLAN GRAHM - Line 30 to Line 40 (Modified by IMTIAQ)
// *******************************************************
// Variables
volatile static long timer_counter = 0; // Labs
volatile int OBBS = 1; // On-board button status (changed to volatile int)
int LSW = 0; // Light switch status
int duration = 0; // Current duration of light period
int LP = 1; // Light Presence

// Two thresholds (hysteresis) so a passing shadow can't flip the switch
#define DARK_LIMIT    800 // light turns ON only below this
#define BRIGHT_LIMIT  1600 // light turns OFF only above this

int light_limit = DARK_LIMIT; // switches it between the two limits above

// ****************************
// IMTIAQ - Line 46 to Line 89
// ****************************
// Timing, servo and SD settings
#define POLL_SECONDS  5 // seconds between light checks
long last_poll = -(long)POLL_SECONDS; // timer_counter value at the last light check (starts "overdue" so the first check is immediate)
long last_change = 0; // timer_counter value when the light switch last changed

// Servo signal on Arduino D6 = PTC2 = FTM0 channel 1 (same FlexTimer pin NXP's own PWM example uses)
#define SERVO_FTM      FTM0
#define SERVO_CHANNEL  kFTM_Chnl_1
#define SERVO_REST_US  1500U
#define SERVO_ON_US    1900U
#define SERVO_OFF_US   1100U

static FATFS g_fileSystem; // FatFs volume object (SD card)
static FIL g_logFile; // log.csv file object

// these names normally come from Config Tools (board/peripherals.h). This project's
// peripherals.h has no PIT or SW3 setup, so they are defined here with the same values Config Tools generates.
// The two handler names must match the startup file (PIT0_IRQHandler, PORTA_IRQHandler) or the ISRs never run.
#ifndef PIT_PERIPHERAL
#define PIT_PERIPHERAL            PIT
#define PIT_CHANNEL_0             kPIT_Chnl_0
#define PIT_CHANNEL_0_IRQHANDLER  PIT0_IRQHandler
#endif
#ifndef SW3_GPIOA_IRQHANDLER
#define SW3_GPIOA_IRQHANDLER      PORTA_IRQHandler
#endif

// PIT channel 0 interrupts once per second (follows NXP's pit driver example)
void pit_init(void) {
	pit_config_t pitConfig;
	PIT_GetDefaultConfig(&pitConfig);
	PIT_Init(PIT_PERIPHERAL, &pitConfig);
	PIT_SetTimerPeriod(PIT_PERIPHERAL, PIT_CHANNEL_0, USEC_TO_COUNT(1000000U, CLOCK_GetFreq(kCLOCK_BusClk)));
	PIT_EnableInterrupts(PIT_PERIPHERAL, PIT_CHANNEL_0, kPIT_TimerInterruptEnable);
	EnableIRQ(PIT0_IRQn);
}

// W3 (PTA4) as a falling-edge interrupt (follows NXP's gpio_input_interrupt example)
void sw3_init(void) {
	CLOCK_EnableClock(kCLOCK_PortA);
	PORT_SetPinMux(PORTA, 4U, kPORT_MuxAsGpio); // PTA4 starts as NMI after reset, so make it a GPIO
	PORTA->PCR[4] |= PORT_PCR_PE_MASK | PORT_PCR_PS_MASK; // pull-up, so the pin idles high
	PORT_SetPinInterruptConfig(PORTA, 4U, kPORT_InterruptFallingEdge); // interrupt when the button is pressed
	EnableIRQ(PORTA_IRQn);
}


// ***********************************
// DECLAN GRAHM - Line 97 to Line 159
// ***********************************
// Interrupt functions
// Labs
void PIT_CHANNEL_0_IRQHANDLER(void) /*ISR to process PIT channel 0 interrupts*/
{
    PIT_ClearStatusFlags(PIT, PIT_CHANNEL_0, kPIT_TimerFlag);
    timer_counter++;
}

// Semi-labs
void delay(void){

    volatile uint32_t i = 0;
    for (i = 0; i < 6500000; ++i) {
        __asm("NOP");
    }
}

// Own function
void SW3_GPIOA_IRQHANDLER(void) {
	GPIO_PortClearInterruptFlags(GPIOA, 1U << 4U);
	OBBS = (OBBS == 1) ? 0 : 1;

	long seconds = timer_counter;
	PRINTF("\r\nOn board button pressed at: %i sec\r\n", seconds);
	delay();
}

// Functional functions
/*
	From google Gemini (GG) for photoresistor
 */
void ADC0_Init(void) {
    // 1. Enable clock gates for PORTB and ADC0
    SIM->SCGC5 |= SIM_SCGC5_PORTB_MASK;
    SIM->SCGC6 |= SIM_SCGC6_ADC0_MASK;

    // 2. Set PTB2 (A0) pin mux to Analog (ALT0 = 0)
    PORTB->PCR[2] &= ~PORT_PCR_MUX_MASK;

    // 3. Configure ADC0: Bus clock/2, 12-bit resolution (MODE = 1), divide by 4 (ADIV = 2)
    ADC0->CFG1 = ADC_CFG1_ADICLK(1) | ADC_CFG1_MODE(1) | ADC_CFG1_ADIV(2);

    // 4. Use default voltage reference (VREFH = 3.3V, VREFL = GND) & software trigger
    ADC0->SC2 = 0;
}

uint16_t ADC0_Read_PTB2(void) {
    // Write channel 12 (ADC0_SE12 = PTB2) to SC1A to start a conversion
    ADC0->SC1[0] = ADC_SC1_ADCH(12);

    // Wait until Conversion Complete Flag (COCO) is set
    while (!(ADC0->SC1[0] & ADC_SC1_COCO_MASK)) {
        // Blocking wait
    }

    // Reading R[0] clears the COCO flag and returns the 12-bit result (0-4095)
    return (uint16_t)ADC0->R[0];
}

/*
	Self made functions with Ai assitance
 */
// Assembly Light
int light_check(uint16_t ldr_raw, int light_limit);
uint32_t millivolt_conv(uint16_t ldr_raw);


// ***********************************
// IMTIAQ - Line 165 to Line 171 (Modified by IMTIAQ)
// ***********************************
char *build_row(char *buf, int hours, int minutes, int seconds); // writes "HH:MM:SS," and returns the end pointer
char *put_state(char *p, int state); // appends "ON\r\n" / "OFF\r\n" and returns the end pointer
uint32_t servo_ticks(uint32_t pulse_us, uint32_t mod); // microseconds -> FlexTimer compare value
void led_setup(void);
void led_on(void);
void led_off(void);
status_t sd_csv_log_row(int duration, int LSW);


// ******************************************
// CLAUDE (Anthropic) - Line 178 to Line 208
// ******************************************
// Servo (D6 / FTM0_CH1, 50 Hz PWM)
void servo_set_us(uint32_t pulse_us) {
	uint32_t ticks = servo_ticks(pulse_us, SERVO_FTM->MOD); // assembly: pulse width -> counter ticks
	SERVO_FTM->CONTROLS[SERVO_CHANNEL].CnV = ticks; // same register write FTM_UpdatePwmDutycycle() does
	FTM_SetSoftwareTrigger(SERVO_FTM, true); // load the new value (as in NXP's PWM example)
}

void servo_init(void) {
	ftm_config_t ftmInfo;
	ftm_chnl_pwm_signal_param_t pwm;

	CLOCK_EnableClock(kCLOCK_PortC); //Pin setup
	PORT_SetPinMux(PORTC, 2U, kPORT_MuxAlt4); // PTC2 = FTM0_CH1

	FTM_GetDefaultConfig(&ftmInfo);
	ftmInfo.prescale = kFTM_Prescale_Divide_64; // 60 MHz / 64 / 50 Hz = 18750 counts, fits in 16 bits
	FTM_Init(SERVO_FTM, &ftmInfo);

	memset(&pwm, 0, sizeof(pwm));
	pwm.chnlNumber = SERVO_CHANNEL;
	pwm.level = kFTM_HighTrue;
	FTM_SetupPwm(SERVO_FTM, &pwm, 1U, kFTM_EdgeAlignedPwm, 50U, CLOCK_GetFreq(kCLOCK_BusClk));
	FTM_StartTimer(SERVO_FTM, kFTM_SystemClock);
	servo_set_us(SERVO_REST_US); // start at rest
}

void servo_flip(int to_on) {
	servo_set_us(to_on ? SERVO_ON_US : SERVO_OFF_US); // push the switch to the requested position
	delay(); delay(); // give the servo time to get there (team delay() reused)
	servo_set_us(SERVO_REST_US); // back to rest so the homeowner can still flip the switch
	delay(); delay();
}


// *******************************************************
// DECLAN GRAHM - Line 214 to Line 258 (Modified by IMTIAQ)
// *******************************************************
void flip_light_switch() {
	duration = (int)(timer_counter - last_change); // how long the switch stayed in the state that is ending
	last_change = timer_counter;
	if (LSW == 1) {
		LSW = 0;
		PRINTF("Light Switch on, turning off\r\n\r\n");
	} else {
		LSW = 1;
		PRINTF("Light Switch off, turning on\r\n\r\n");
	}
	if (LSW) { led_on(); } else { led_off(); } // onboard LED mirrors the switch (before the servo, so they change together)
	servo_flip(LSW); // LSW now holds the NEW state: 1 = push switch ON, 0 = push switch OFF
	sd_csv_log_row(duration, LSW);
}

void SD_times(int duration, int *hours, int *minutes, int *seconds);
// Semi GG
status_t sd_csv_log_row(int duration, int LSW) {
	PRINTF("Flip detected, sending data to SD Card");
	char row_buf[48];

	// Convert duration to hours, minutes, and seconds
	int hours;
	int minutes;
	int seconds;
	SD_times(duration, &hours, &minutes, &seconds);

	char *end = build_row(row_buf, hours, minutes, seconds); // "HH:MM:SS,"
	end = put_state(end, LSW);                               // + "ON\r\n" or "OFF\r\n"

	UINT written;
	FRESULT fr = f_open(&g_logFile, _T("/log.csv"), FA_WRITE | FA_OPEN_APPEND);
	if (fr != FR_OK) {
		PRINTF(" - SD open failed (%d)\r\n", fr);
		return kStatus_Fail;
	}
	fr = f_write(&g_logFile, row_buf, (UINT)(end - row_buf), &written);
	f_close(&g_logFile); // close after every row so pulling the card never loses data
	if (fr != FR_OK || written != (UINT)(end - row_buf)) {
		PRINTF(" - SD write failed (%d)\r\n", fr);
		return kStatus_Fail;
	}
	PRINTF(" - row saved\r\n");
	return kStatus_Success;
}


// ******************************************
// CLAUDE (Anthropic) - Line 265 to Line 319
// ******************************************
// SD card start-up (assumes the SD card is always inserted in J15)
status_t sd_init(void) {
	const TCHAR driverNumberBuffer[3U] = {SDDISK + '0', ':', '/'};
	const char header[] = "prev_state_duration,switch_now\r\n"; // CSV column names
	UINT written;

	// Configure SDHC0 bus pins (PTE0-PTE5) and Card Detect (PTE6)
	CLOCK_EnableClock(kCLOCK_PortE);
	const port_pin_config_t sd_pin_cfg = {
		kPORT_PullUp, kPORT_FastSlewRate, kPORT_PassiveFilterDisable,
		kPORT_OpenDrainDisable, kPORT_HighDriveStrength, kPORT_MuxAlt4, kPORT_UnlockRegister
	};
	for (uint32_t pin = 0U; pin <= 5U; pin++) {
		PORT_SetPinConfig(PORTE, pin, &sd_pin_cfg);
	}
	// Card detect pin PTE6 (GPIO, pull-down): the SDK's SD_Init() reads it and waits until it reads high
	const port_pin_config_t cd_pin_cfg = {
		kPORT_PullDown, kPORT_FastSlewRate, kPORT_PassiveFilterDisable,
		kPORT_OpenDrainDisable, kPORT_LowDriveStrength, kPORT_MuxAsGpio, kPORT_UnlockRegister
	};
	PORT_SetPinConfig(PORTE, 6U, &cd_pin_cfg);

	SYSMPU_Enable(SYSMPU, false); // SDHC DMA requires the MPU off
	BOARD_SD_Config(&g_sd, NULL, BOARD_SDMMC_SD_HOST_IRQ_PRIORITY, NULL);
	if (SD_HostInit(&g_sd) != kStatus_Success) {
		PRINTF("\r\nSD host init fail\r\n");
		return kStatus_Fail;
	}

	SD_SetCardPower(&g_sd, false); // reset card power state before mounting
	SD_SetCardPower(&g_sd, true);
	PRINTF("Mounting SD card...\r\n");

	if (f_mount(&g_fileSystem, driverNumberBuffer, 0U)) {
		PRINTF("Mount volume failed.\r\n");
		return kStatus_Fail;
	}
#if (FF_FS_RPATH >= 2U)
	if (f_chdrive((char const *)&driverNumberBuffer[0U])) {
		PRINTF("Change drive failed.\r\n");
		return kStatus_Fail;
	}
#endif

	// Create log.csv with a header line the first time only
	if (f_open(&g_logFile, _T("/log.csv"), FA_WRITE | FA_OPEN_APPEND) != FR_OK) {
		PRINTF("Open log.csv failed.\r\n");
		return kStatus_Fail;
	}
	if (f_size(&g_logFile) == 0) {
		f_write(&g_logFile, header, sizeof(header) - 1U, &written);
	}
	f_close(&g_logFile);
	PRINTF("SD card ready, logging to /log.csv\r\n");
	return kStatus_Success;
}


// *******************************************************
// DECLAN GRAHM - Line 325 to Line 388 (Modified by IMTIAQ)
// *******************************************************
int main(void) {

    /* Init board hardware. */
    BOARD_InitBootPins();
    BOARD_InitBootClocks();
    BOARD_InitBootPeripherals();

    ADC0_Init(); // GG

    volatile uint16_t ldr_raw = 0; // GG
#ifndef BOARD_INIT_DEBUG_CONSOLE_PERIPHERAL
    /* Init FSL debug console. */
    BOARD_InitDebugConsole();
#endif

    gpio_pin_config_t sw_config = {kGPIO_DigitalInput,0,}; // Labs

    PRINTF("\r\n --- Program Start --- \r\n");

    pit_init(); // 1-second PIT tick
    PIT_StartTimer(PIT_PERIPHERAL, PIT_CHANNEL_0); // Labs
    GPIO_PinInit(BOARD_SW3_GPIO, BOARD_SW3_GPIO_PIN, &sw_config); // Labs
    sw3_init(); // SW3 button interrupt

    led_setup();
    servo_init(); // 50 Hz PWM on D6, servo to rest position
    sd_init(); // mount the SD card and create log.csv
    last_change = timer_counter; // time the first light period from here

    while (1) { // GG
    	if (OBBS && (timer_counter - last_poll) >= POLL_SECONDS){
    		last_poll = timer_counter;
    		ldr_raw = ADC0_Read_PTB2(); // GG
    		uint32_t mv = millivolt_conv(ldr_raw);

			light_limit = LSW ? BRIGHT_LIMIT : DARK_LIMIT; // light on -> wait for bright, light off -> wait for dark
			LP = light_check(ldr_raw, light_limit);
			if (LP == LSW) {
				PRINTF("\r\nLight is same as switch\r\nRun flip switch function\r\n");
				flip_light_switch();
			}
			if (ldr_raw >= light_limit) { // TESTING
				PRINTF("\r\nLight is => %d, light switch should be off\r\n", light_limit);
			} else {
				PRINTF("\r\nLight is < %d, light switch should be on\r\n", light_limit);
			}

			PRINTF("ldr_raw: %u\r\n", ldr_raw); // GG
			PRINTF("Voltage: %u.%0.3u V\r\n", mv/1000U, mv % 1000U); // GG

    	}
    }

    /* Force the counter to be placed into memory. */
    volatile static int i = 0 ;
    /* Enter an infinite loop, just incrementing a counter. */
    while(1) {
        i++ ;
        /* 'Dummy' NOP to allow source level single stepping of
            tight while() loop */
        __asm volatile ("nop");
    }
    return 0 ;
}