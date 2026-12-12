@ ---------------------------------------------------------------------------
@ AI DECLARATION:
@ Gemini (Google) and Claude (Anthropic) was used as aid in understanding 
@ coding concepts and an intial draft of inline comments with adjustments 
@ made manually to the individual comments as necessary. 
@
@ NOTE: Any code block that was GENERATED with AI has been marked
@ ---------------------------------------------------------------------------

@***********************************
@ DECLAN GRAHM - Line 13 to Line 77
@***********************************
.syntax unified             @ unified syntax used
.cpu cortex-m4              @ cpu is cortex-m4
.thumb                      @ use thumb encoding

.text                       @ put code in the code section

@ LP = (ldr_raw >= light_limit) ? 1 : 0;
.global light_check
.type light_check, %function

@ ldr_raw = r0, light_limit = r1, result = r0
light_check: 	@ if light => limit then LP = 1 else LP = 0
	push {lr}

	cmp r0, r1
	bhs higher

	mov r0, #0
	pop {pc}

higher:			@ make result 1
	mov r0, #1
	pop {pc}


@ uint32_t mv = (ldr_raw * 3300U) / 4095U; // GG
.global millivolt_conv
.type millivolt_conv, %function

@ ldr_raw = r0
millivolt_conv: @ convert raw to millivolts
	movw r1, #3300
	movw r2, #4095
	mul r0, r0, r1
	udiv r0, r0, r2
	bx lr


@	int hours = duration / 3600;
@	int minutes = (duration % 3600) / 60;
@	int seconds = duration % 60;
.global SD_times
.type SD_times, %function

SD_times: @ duration = r0, hours = r1, minutes = r2, seconds = r3
	push {r4, r5}

	movw r12, #3600
	udiv r4, r0, r12	@ duration / 3600 = hours
	str r4, [r1]		@ store hours

	mul r5, r4, r12		@ r5 = hours * 3600
	sub r0, r0, r5		@ remaining duration = duration - hour total

	mov r12, #60
	udiv r4, r0, r12	@ duration / 60 = minutes
	str r4, [r2]		@ store minutes

	mul r5, r4, r12		@ r5 = minutes * 60
	sub r0, r0, r5		@ remaining duration = duration - minute total

	str r0, [r3]

	pop {r4, r5}
	bx lr


@******************************************
@ CLAUDE (Anthropic) - Line 85 to Line 170
@******************************************
@ char *put2(char *p, int value)  - write value (0-99) as two ASCII digits at p
@ p = r0, value = r1, returns r0 = p + 2
.type put2, %function

put2:
	push {r4, lr}			@ save R4 and return address (Lab 5)

	cmp r1, #99				@ only two digits fit
	it hi
	movhi r1, #99			@ clamp anything above 99 to 99 (Lab 4 "it" style)

	mov r4, #10
	udiv r2, r1, r4			@ r2 = value / 10 = tens digit
	mul r3, r2, r4			@ r3 = tens * 10
	sub r3, r1, r3			@ r3 = value - tens * 10 = ones digit

	add r2, r2, #'0'		@ tens digit to ASCII
	strb r2, [r0], #1		@ store it and post-increment the pointer (Lab 4)
	add r3, r3, #'0'		@ ones digit to ASCII
	strb r3, [r0], #1		@ store it and post-increment the pointer

	pop {r4, pc}			@ restore R4 and return (Lab 5)


@ char *build_row(char *buf, int hours, int minutes, int seconds)
@ writes "HH:MM:SS," at buf and returns a pointer just after the comma
@ buf = r0, hours = r1, minutes = r2, seconds = r3, returns r0
.global build_row
.type build_row, %function

build_row:
	push {r4, r5, r6, lr}	@ save the registers we use (Lab 5)

	mov r4, r2				@ keep minutes (put2 changes r2 and r3)
	mov r5, r3				@ keep seconds

	bl put2					@ write hours, r0 now points past them
	mov r6, #':'
	strb r6, [r0], #1		@ write ':' and advance

	mov r1, r4				@ minutes
	bl put2
	strb r6, [r0], #1		@ write ':' and advance

	mov r1, r5				@ seconds
	bl put2
	mov r6, #','
	strb r6, [r0], #1		@ write ',' (CSV column separator)

	pop {r4, r5, r6, pc}	@ restore registers and return


@ char *put_state(char *p, int state)
@ copies "ON\r\n" (state == 1) or "OFF\r\n" (state == 0) to p and ends it with a null
@ p = r0, state = r1, returns r0 = pointer at the null
.global put_state
.type put_state, %function

put_state:
	cmp r1, #1				@ is the light switch on?
	ite eq
	ldreq r2, =str_on		@ yes: source string is "ON"
	ldrne r2, =str_off		@ no: source string is "OFF"

ps_copy:
	ldrb r3, [r2], #1		@ load character and post-increment the source (Lab 4)
	cbz r3, ps_done			@ stop at the null terminator (Lab 4)
	strb r3, [r0], #1		@ store character and advance the destination
	b ps_copy				@ next character

ps_done:
	strb r3, [r0]			@ write the null terminator (R3 is 0), do not advance
	bx lr


@ uint32_t servo_ticks(uint32_t pulse_us, uint32_t mod)
@ converts a servo pulse width in microseconds to a FlexTimer compare value
@ ticks = pulse_us * (MOD + 1) / 20000   (20000 us = one 50 Hz servo period)
@ pulse_us = r0, mod = r1, returns r0
.global servo_ticks
.type servo_ticks, %function

servo_ticks:
	add r1, r1, #1			@ counts per period = MOD + 1
	mul r0, r0, r1			@ pulse_us * counts per period
	movw r2, #20000			@ servo period in us
	udiv r0, r0, r2			@ divide by the period (same idea as millivolt_conv)
	bx lr


@***********************************
@ IMTIAQ - Line 177 to Line 245
@***********************************
@ void led_setup(void) - Lab 7 "setup": RGB LED pins to GPIO outputs, all LEDs off
.global led_setup
.type led_setup, %function

led_setup:
	ldr r1, =0x40048038		@ System Clock Gate Control Register 5 (SIM_SCGC5)
	ldr r0, [r1]			@ read current register value
	orr r0, r0, #(1<<10)	@ enable clock for port B (bit 10)
	orr r0, r0, #(1<<13)	@ enable clock for port E (bit 13)
	str r0, [r1]			@ apply the new settings

	ldr r1, =0x4004A058		@ PORTB_PCR22 (Red)
	mov r0, #0x00000100		@ set pin to GPIO mode
	str r0, [r1]
	ldr r1, =0x4004A054		@ PORTB_PCR21 (Blue)
	mov r0, #0x00000100		@ set pin to GPIO mode
	str r0, [r1]
	ldr r1, =0x4004D068		@ PORTE_PCR26 (Green)
	mov r0, #0x00000100		@ set pin to GPIO mode
	str r0, [r1]

	ldr r1, =0x400FF054		@ GPIOB_PDDR
	ldr r0, [r1]			@ read so other pins keep their direction
	orr r0, r0, #(1<<22)	@ pin 22 (Red) output
	orr r0, r0, #(1<<21)	@ pin 21 (Blue) output
	str r0, [r1]
	ldr r1, =0x400FF114		@ GPIOE_PDDR
	ldr r0, [r1]
	orr r0, r0, #(1<<26)	@ pin 26 (Green) output
	str r0, [r1]
	b led_off				@ jump to led_off so the LEDs start dark (led_off returns to our caller)


@ void led_on(void) - Lab 7 "func_led_on": Red and Blue LEDs on (outputs LOW), Green off
.global led_on
.type led_on, %function

led_on:
	ldr r1, =0x400FF040		@ GPIOB_PDOR
	ldr r0, [r1]
	bic r0, r0, #(1<<22)	@ Red LOW = on
	bic r0, r0, #(1<<21)	@ Blue LOW = on
	str r0, [r1]
	ldr r1, =0x400FF100		@ GPIOE_PDOR
	ldr r0, [r1]
	orr r0, r0, #(1<<26)	@ Green HIGH = off
	str r0, [r1]
	bx lr


@ void led_off(void) - Lab 7 "func_led_off": all three LEDs off (outputs HIGH)
.global led_off
.type led_off, %function

led_off:
	ldr r1, =0x400FF040		@ GPIOB_PDOR
	ldr r0, [r1]
	orr r0, r0, #(1<<22)	@ Red HIGH = off
	orr r0, r0, #(1<<21)	@ Blue HIGH = off
	str r0, [r1]
	ldr r1, =0x400FF100		@ GPIOE_PDOR
	ldr r0, [r1]
	orr r0, r0, #(1<<26)	@ Green HIGH = off
	str r0, [r1]
	bx lr


.data						@ strings used by put_state (Lab 4 style)
str_on:  .string "ON\r\n"
str_off: .string "OFF\r\n"