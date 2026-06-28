// LCD MENU + EEPROM SETTINGS
#define F_CPU 7372800UL

#include <avr/io.h>
#include <util/delay.h>
#include <stdio.h>
#include <avr/interrupt.h>
#include <avr/eeprom.h>

#include "myLCD_new.h"

//==================================================
// MOTOR + PWM
//==================================================
#define IN1         PE2
#define IN2         PE4
#define PWM_MOTOR   PE3

// Thoi gian motor chay de mo/dong mai (don vi: ms)

uint8_t just_started = 1;
#define BTN_MENU    PC7

//==================================================
// DHT11
//==================================================
#define DHT_DDR     DDRC
#define DHT_PORT    PORTC
#define DHT_PIN     PINC
#define DHT_INPUT   PC6
static uint32_t mode_show_tick = 0;
#define MODE_SHOW_MS 2000UL  // Hien 2 giay
//==================================================
// CAU HINH AUTO MODE
//==================================================
#define RAIN_DELAY_MS   5000UL  // Cho 5s sau khi het mua
#define TEMP_HYST       2       // Bien do tre nhiet do (2 C)
#define LIGHT_HYST      10      // Bien do tre anh sang (10%)
#define HUM_HYST        5       // Bien do tre do am (5%)

//==================================================
// SOFTWARE I2C FOR DS1307 / DS3232
//==================================================
#define SDA PF1
#define SCL PF2

#define RTC_ADDR 0xD0

#define SDA_HIGH() PORTF |= (1<<SDA)
#define SDA_LOW()  PORTF &= ~(1<<SDA)

#define SCL_HIGH() PORTF |= (1<<SCL)
#define SCL_LOW()  PORTF &= ~(1<<SCL)

//==================================================
// EEPROM
//==================================================
uint8_t EEMEM saved_state;

uint8_t EEMEM ee_temp_threshold  = 32;
uint8_t EEMEM ee_hum_threshold   = 85;
uint8_t EEMEM ee_light_threshold = 70;
uint8_t EEMEM ee_mode = 0;
//==================================================
// SYSTEM TICK (ms)
//==================================================
volatile uint32_t sysTick = 0;

//==================================================
// TIMER0 INTERRUPT (~1ms/tick)
//==================================================
ISR(TIMER0_OVF_vect)
{
	TCNT0 = 178;
	sysTick++;
}

//==================================================
// SYSTEM ON/OFF
//==================================================
volatile uint8_t system_on = 0;

//==================================================
// MOTOR STATE (thay the limit switch)
//==================================================
// motor_state: 0 = dung, 1 = dang mo, 2 = dang dong
typedef enum { MOTOR_STOP_STATE = 0, MOTOR_OPENING, MOTOR_CLOSING } MotorState;
volatile MotorState motor_state = MOTOR_STOP_STATE;

//==================================================
// TIMER0 INIT
//==================================================
void Timer0_init()
{
	TCCR0 = 0x00;
	TCCR0 |= (1<<CS02) | (1<<CS00);
	TCNT0 = 178;
	TIMSK |= (1<<TOIE0);
}

//==================================================
// MOTOR
//==================================================
void Motor_init()
{
	DDRE |= (1<<IN1) | (1<<IN2) | (1<<PWM_MOTOR);
	PORTE &= ~((1<<IN1) | (1<<IN2));
}

void Motor_OUT()
{
	PORTE |= (1<<IN1);
	PORTE &= ~(1<<IN2);
	OCR3A = 180;
}

void Motor_IN()
{
	PORTE &= ~(1<<IN1);
	PORTE |= (1<<IN2);
	OCR3A = 180;
}

void Motor_STOP()
{
	// Dung tu do (coast): tat ca 2 chan IN = 0
	PORTE &= ~((1<<IN1) | (1<<IN2));
	OCR3A = 0;
}

//==================================================
// PWM (PE3: Motor, PE5: LED)
//==================================================
void PWM_init()
{
	DDRE |= (1<<PE3) | (1<<PE5);

	TCCR3A = (1<<COM3A1) | (1<<COM3C1) | (1<<WGM30);
	TCCR3B = (1<<WGM32) | (1<<CS31);

	OCR3A = 0;  // Tat Motor
	OCR3C = 0;  // Tat LED
}

//==================================================
// LED AUTO BRIGHTNESS
//==================================================
void LED_set_brightness(uint8_t light_percent)
{
	if(light_percent > 100) light_percent = 100;
	uint8_t led_percent = 100 - light_percent;
	OCR3C = (uint16_t)(led_percent * 255) / 100;
}

//==================================================
// ADC
//==================================================
void ADC_init()
{
	ADMUX  = (1<<REFS0);
	ADCSRA = (1<<ADEN) | (1<<ADPS2) | (1<<ADPS1) | (1<<ADPS0);
}

uint16_t ADC_read(uint8_t ch)
{
	ch &= 0x07;
	ADMUX = (ADMUX & 0xE0) | ch;
	ADCSRA |= (1<<ADSC);
	while(ADCSRA & (1<<ADSC));
	return ADCW;
}

//==================================================
// DHT11
//==================================================
void Request()
{
	DHT_DDR  |=  (1<<DHT_INPUT);
	DHT_PORT &= ~(1<<DHT_INPUT);
	_delay_ms(2);
	DHT_PORT |=  (1<<DHT_INPUT);
	_delay_us(30);
	DHT_DDR  &= ~(1<<DHT_INPUT);
}

uint8_t Response()
{
	uint8_t r = 0;
	_delay_us(40);
	if(!(DHT_PIN & (1<<DHT_INPUT)))
	{
		_delay_us(80);
		if(DHT_PIN & (1<<DHT_INPUT)) r = 1;
		_delay_us(80);
	}
	return r;
}

uint8_t Receive_data()
{
	uint8_t data = 0;
	for(uint8_t i = 0; i < 8; i++)
	{
		while(!(DHT_PIN & (1<<DHT_INPUT)));
		_delay_us(30);
		if(DHT_PIN & (1<<DHT_INPUT))
		data = (data << 1) | 1;
		else
		data = (data << 1);
		while(DHT_PIN & (1<<DHT_INPUT));
	}
	return data;
}

//==================================================
// SOFTWARE I2C
//==================================================
void I2C_init()
{
	DDRF |= (1<<SDA) | (1<<SCL);
	SDA_HIGH();
	SCL_HIGH();
}

void I2C_Start()
{
	SDA_HIGH(); SCL_HIGH(); _delay_us(5);
	SDA_LOW();  _delay_us(5);
	SCL_LOW();
}

void I2C_Stop()
{
	SDA_LOW(); SCL_HIGH(); _delay_us(5);
	SDA_HIGH(); _delay_us(5);
}

void I2C_Write(uint8_t data)
{
	for(uint8_t i = 0; i < 8; i++)
	{
		if(data & 0x80) SDA_HIGH(); else SDA_LOW();
		SCL_HIGH(); _delay_us(5);
		SCL_LOW();
		data <<= 1;
	}
	SDA_HIGH(); SCL_HIGH(); _delay_us(5); SCL_LOW();
	DDRF |= (1<<SDA);
}

uint8_t I2C_Read(uint8_t ack)
{
	uint8_t data = 0;
	DDRF &= ~(1<<SDA);
	for(uint8_t i = 0; i < 8; i++)
	{
		data <<= 1;
		SCL_HIGH(); _delay_us(5);
		if(PINF & (1<<SDA)) data |= 1;
		SCL_LOW(); _delay_us(5);
	}
	DDRF |= (1<<SDA);
	if(ack) SDA_LOW(); else SDA_HIGH();
	SCL_HIGH(); _delay_us(5); SCL_LOW();
	SDA_HIGH();
	return data;
}

//==================================================
// RTC
//==================================================
uint8_t BCD_to_Dec(uint8_t val) { return ((val >> 4) * 10) + (val & 0x0F); }
uint8_t Dec_to_BCD(uint8_t val) { return ((val / 10) << 4) | (val % 10); }

void RTC_ReadTime(uint8_t *h, uint8_t *m, uint8_t *s)
{
	I2C_Start();
	I2C_Write(RTC_ADDR);
	I2C_Write(0x00);
	I2C_Start();
	I2C_Write(RTC_ADDR | 1);
	*s = BCD_to_Dec(I2C_Read(1));
	*m = BCD_to_Dec(I2C_Read(1));
	*h = BCD_to_Dec(I2C_Read(0) & 0x3F);
	I2C_Stop();
}

void RTC_SetTime(uint8_t h, uint8_t m, uint8_t s)
{
	I2C_Start();
	I2C_Write(RTC_ADDR);
	I2C_Write(0x00);
	I2C_Write(Dec_to_BCD(s) & 0x7F);
	I2C_Write(Dec_to_BCD(m));
	I2C_Write(Dec_to_BCD(h));
	I2C_Stop();
}

//==================================================
// DOC SYSTICK AN TOAN
//==================================================
uint32_t get_sysTick()
{
	uint32_t val;
	cli();
	val = sysTick;
	sei();
	return val;
}

//==================================================
// UART0
//==================================================
void UART0_Init()
{
	UBRR0H = 0;
	UBRR0L = 47;
	UCSR0A = 0;
	UCSR0B = (1<<RXEN0) | (1<<TXEN0);
	UCSR0C = (1<<UCSZ01) | (1<<UCSZ00);
}

char UART0_ReadNonBlock()
{
	if(UCSR0A & (1<<RXC0)) return UDR0;
	return 0;
}

//==================================================
// MAIN
//==================================================
int main(void)
{
	uint16_t adc_value;
	uint8_t  light_percent;

	uint8_t  menu_mode  = 0;
	uint8_t  menu_index = 0;

	uint8_t  dht_counter  = 0;
	uint8_t  lcd_counter  = 0;
	uint8_t  display_page = 0;

	uint8_t  rain_detected, mode = 0;
	uint8_t  current_state;
	uint8_t  last_saved_state = 255;

	// ---------- BIEN DIEU KHIEN MOTOR THEO THOI GIAN ----------
	// 1 = da chay xong (= limit switch ao)
	// ----------------------------------------------------------

	uint8_t  temp_threshold;
	uint8_t  hum_threshold;
	uint8_t  light_threshold;

	char     buffer[17];

	uint8_t  temperature = 0;
	uint8_t  humidity    = 0;

	uint8_t  Rh_byte1, Rh_byte2, Temp_byte1, Temp_byte2, checksum;
	uint16_t temp_raw, hum_raw;

	uint32_t last_rain_tick = 0;
	uint8_t  is_wet = 0;

	uint8_t  hour = 0, minute = 0, second = 0;

	// ---- INIT ----
	init_LCD(); clr_LCD();
	Motor_init();
	PWM_init();
	ADC_init();
	I2C_init();
	Timer0_init();
	UART0_Init();
	sei();

	DDRA  |=  (1<<PA1);
	PORTA &= ~(1<<PA1);

	PORTC |= (1<<PC6);
	DDRC  &= ~((1<<PC0)|(1<<PC1)|(1<<PC2)|(1<<PC3)|(1<<PC4)|(1<<PC5)|(1<<PC7));
	PORTC |=  ((1<<PC0)|(1<<PC1)|(1<<PC2)|(1<<PC3)|(1<<PC4)|(1<<PC5)|(1<<PC7));

	DDRB  &= ~((1<<PB1)|(1<<PB2));
	PORTB |=  (1<<PB1)|(1<<PB2);
	DDRC &= ~((1 << PC4) | (1 << PC5)); // Input
	PORTC |= (1 << PC4) | (1 << PC5);   // Pull-up
	// Doc EEPROM
	current_state     = eeprom_read_byte(&saved_state);
	last_saved_state  = current_state;
	temp_threshold    = eeprom_read_byte(&ee_temp_threshold);
	hum_threshold     = eeprom_read_byte(&ee_hum_threshold);
	light_threshold   = eeprom_read_byte(&ee_light_threshold);
	mode = eeprom_read_byte(&ee_mode);
	if(mode > 1) mode = 0;
	if(temp_threshold  > 60)  temp_threshold  = 32;
	if(hum_threshold   > 100) hum_threshold   = 85;
	if(light_threshold > 100) light_threshold = 70;
	if(current_state   > 1)   current_state   = 0;

	move_LCD(1,1); putStr_LCD("SMART ROOF");
	move_LCD(2,1); putStr_LCD(current_state ? "LAST: OPEN" : "LAST: CLOSE");
	_delay_ms(1500);
	clr_LCD();

	static uint32_t last_up_tick   = 0;
	static uint32_t last_down_tick = 0;
	static uint32_t last_next_tick = 0;

	while(1)
	{
		static uint32_t prevTick = 0;
		if(sysTick - prevTick < 10) continue;
		prevTick = sysTick;

		char uart_cmd = UART0_ReadNonBlock();

		// ---- SYSTEM ON/OFF ----
		if(uart_cmd == 'S') { system_on = 1; clr_LCD();}
		if(uart_cmd == 'X') { system_on = 0; clr_LCD(); }

		if(!system_on)
		{
			Motor_STOP();
			motor_state = MOTOR_STOP_STATE;
			move_LCD(1,1); putStr_LCD("SYSTEM OFF   ");
			move_LCD(2,1); putStr_LCD("PRESS START  ");
			continue;
		}

		// ---- DHT11 ----
		if(dht_counter >= 200)
		{
			Request();
			if(Response())
			{
				Rh_byte1   = Receive_data();
				Rh_byte2   = Receive_data();
				Temp_byte1 = Receive_data();
				Temp_byte2 = Receive_data();
				checksum   = Receive_data();

				if((uint8_t)( Rh_byte1 + Rh_byte2 + Temp_byte1 + Temp_byte2) == checksum)
				{
					hum_raw    = ((uint16_t)Rh_byte1   << 8) | Rh_byte2;
					temp_raw   = ((uint16_t)Temp_byte1 << 8) | Temp_byte2;
					humidity    = hum_raw  / 10;
					temp_raw   &= 0x7FFF;
					temperature = temp_raw / 10;
				}
			}
			dht_counter = 0;
		}

		// ---- RTC ----
		static uint32_t last_rtc_update = 0;
		if(get_sysTick() - last_rtc_update >= 1000)
		{
			RTC_ReadTime(&hour, &minute, &second);
			last_rtc_update = get_sysTick();
			if(hour   > 23) hour   = 0;
			if(minute > 59) minute = 0;
			if(second > 59) second = 0;
		}

		// ---- SYNC THOI GIAN TU PYTHON ----
		if(uart_cmd == '#')
		{
			uint8_t h, m, s;
			char time_str[6];
			for(uint8_t i = 0; i < 6; i++)
			{
				while(!(UCSR0A & (1<<RXC0)));
				time_str[i] = UDR0;
			}
			h = (time_str[0]-'0')*10 + (time_str[1]-'0');
			m = (time_str[2]-'0')*10 + (time_str[3]-'0');
			s = (time_str[4]-'0')*10 + (time_str[5]-'0');
			RTC_SetTime(h, m, s);
		}

		// ---- SENSOR ----
		rain_detected = ((PINC & (1<<PC0)) == 0);
		adc_value     = ADC_read(0);
		light_percent = 100 - ((adc_value * 100UL) / 1023);
		LED_set_brightness(light_percent);

		// ---- MODE TOGGLE ----
		if(uart_cmd == 'M')
		{
			mode ^= 1;
			eeprom_update_byte(&ee_mode, mode);
			mode_show_tick = get_sysTick();
			clr_LCD();
		}

		// ---- MENU TOGGLE ----
		if(uart_cmd == 'E') { menu_mode ^= 1; clr_LCD(); }

		//========================================
		// AUTO MODE - QUYET DINH current_state
		//========================================
		if(mode == 0)
		{
			if(rain_detected)
			{
				last_rain_tick = get_sysTick();
				is_wet = 1;
			}
			else
			{
				if(get_sysTick() - last_rain_tick >= RAIN_DELAY_MS)
				is_wet = 0;
			}

			if(hour >= 18 || hour <= 5)
			current_state = 0;
			else if(is_wet)
			current_state = 0;
			else if(humidity >= hum_threshold)
			current_state = 0;
			else
			{
				if(current_state == 0)
				{
					if(
					light_percent >= light_threshold ||
					(humidity <= (hum_threshold - HUM_HYST)&&temperature >= temp_threshold))
					current_state = 1;
				}
				else
				{
					if(temperature < (temp_threshold - TEMP_HYST) &&
					light_percent < (light_threshold - LIGHT_HYST))
					current_state = 0;
				}
			}
		}
		
		//========================================
		// MANUAL MODE
		//========================================
		else
		{
			if(uart_cmd == 'O') current_state = 1;
			if(uart_cmd == 'C') current_state = 0;
		}

		//========================================
		// LCD
		//========================================
		if(menu_mode)
		{
			move_LCD(1,1); putStr_LCD("                ");
			move_LCD(2,1); putStr_LCD("                ");
			move_LCD(1,1);

			if(menu_index == 0)
			sprintf(buffer, "TEMP:%02dC",   temp_threshold);
			else if(menu_index == 1)
			sprintf(buffer, "HUM :%02d%%",  hum_threshold);
			else
			sprintf(buffer, "LIGHT:%02d%%", light_threshold);

			putStr_LCD(buffer);
			move_LCD(2,1); putStr_LCD("UP DN NEXT");

			// Nut UP
			if(uart_cmd == 'U')
			{
				if(get_sysTick() - last_up_tick >= 200)
				{
					if(menu_index == 0)      temp_threshold++;
					else if(menu_index == 1) hum_threshold++;
					else                     light_threshold++;
					last_up_tick = get_sysTick();
				}
			}
			else last_up_tick = get_sysTick() - 200;

			// Nut DOWN
			if(uart_cmd == 'D')
			{
				if(get_sysTick() - last_down_tick >= 200)
				{
					if(menu_index == 0)      temp_threshold--;
					else if(menu_index == 1) hum_threshold--;
					else                     light_threshold--;
					last_down_tick = get_sysTick();
				}
			}
			else last_down_tick = get_sysTick() - 200;

			// Nut NEXT
			if(uart_cmd == 'N')
			{
				if(get_sysTick() - last_next_tick >= 300)
				{
					menu_index++;
					if(menu_index > 2)
					{
						menu_index = 0;
						menu_mode  = 0;
						eeprom_update_byte(&ee_temp_threshold,  temp_threshold);
						eeprom_update_byte(&ee_hum_threshold,   hum_threshold);
						eeprom_update_byte(&ee_light_threshold, light_threshold);
						clr_LCD();
					}
					last_next_tick = get_sysTick();
				}
			}
			else last_next_tick = get_sysTick() - 300;
		}
		else
		{
			move_LCD(1,1);
			sprintf(buffer, "%02d:%02d T:%02dC   ", hour, minute, temperature);
			putStr_LCD(buffer);

			move_LCD(2,1);
			sprintf(buffer, "H:%02d%% L:%02d%%     ", humidity, light_percent);
			putStr_LCD(buffer);
			move_LCD(1,1);
			sprintf(buffer, "%02d:%02d T:%02dC   ", hour, minute, temperature);
			putStr_LCD(buffer);

			move_LCD(2,1);

			// Vua bam M: hien AUTO/MANUAL
			if(get_sysTick() - mode_show_tick < MODE_SHOW_MS)
			{
				// Hien thi tam thoi AUTO/MANUAL sau khi bam M
				sprintf(buffer, "%-16s", (mode ? "MANUAL" : "AUTO"));
				putStr_LCD(buffer);
			}
			else if(motor_state == MOTOR_OPENING)
			{
				// Hien thi khi dang mo (tu dong xoa khi motor stop)
				sprintf(buffer, "%-16s", "OPENING...");
				putStr_LCD(buffer);
			}
			else if(motor_state == MOTOR_CLOSING)
			{
				// Hien thi khi dang dong (tu dong xoa khi motor stop)
				sprintf(buffer, "%-16s", "CLOSING...");
				putStr_LCD(buffer);
			}
			else
			{
				// Binh thuong: hien do am va anh sang lien tuc
				sprintf(buffer, "H:%02d%% L:%02d%%     ", humidity, light_percent);
				putStr_LCD(buffer);
			}
		}
		//========================================
		// DIEU KHIEN MOTOR THEO THOI GIAN 10 GIAY
		//
		// Logic:
		//   - Neu current_state thay doi -> khoi dong motor
		//   - Motor chay MOTOR_RUN_TIME_MS ms roi tu dong dung
		//   - Luu EEPROM sau khi hoan thanh
		//========================================
		uint8_t sw_open  = !(PINC & (1<<PC2));
		uint8_t sw_close = !(PINC & (1<<PC3));

		static uint8_t prev_state_motor = 255;

		if(just_started)
		{
			prev_state_motor = current_state;
			motor_state      = MOTOR_STOP_STATE;
			Motor_STOP();
			just_started = 0;
		}
		else if(mode == 1)  // MANUAL
		{
			if(uart_cmd == 'O')
			{
				current_state    = 1;
				prev_state_motor = 1;
				Motor_OUT();
				motor_state = MOTOR_OPENING;
			}
			else if(uart_cmd == 'C')
			{
				current_state    = 0;
				prev_state_motor = 0;
				Motor_IN();
				motor_state = MOTOR_CLOSING;
			}
		}
		else  // AUTO
		{
			if(prev_state_motor != current_state)
			{
				if(current_state == 1)
				{ Motor_OUT(); motor_state = MOTOR_OPENING; }
				else
				{ Motor_IN();  motor_state = MOTOR_CLOSING; }
				prev_state_motor = current_state;
			}
		}

		// Dung motor khi cham cong tac - luu EEPROM
		if(motor_state == MOTOR_OPENING && sw_open)
		{
			Motor_STOP();
			motor_state = MOTOR_STOP_STATE;
			if(last_saved_state != 1)
			{
				eeprom_update_byte(&saved_state, 1);
				last_saved_state = 1;
			}
		}
		else if(motor_state == MOTOR_CLOSING && sw_close)
		{
			Motor_STOP();
			motor_state = MOTOR_STOP_STATE;
			if(last_saved_state != 0)
			{
				eeprom_update_byte(&saved_state, 0);
				last_saved_state = 0;
			}
		}

		// ---- UART SEND ----
		static uint32_t last_uart_send = 0;
		if(get_sysTick() - last_uart_send >= 500)
		{
			char tx_buffer[50];
			sprintf(tx_buffer,
			"%d|%d|%d|%s|%02d:%02d|%d|%d|%d|%d\n",
			temperature,
			
			
			humidity,
			light_percent,
			(mode == 0 ? "AUTO" : "MANUAL"),
			hour,
			minute,
			rain_detected ? 1 : 0,
			temp_threshold,
			hum_threshold,
			light_threshold);

			for(uint8_t i = 0; tx_buffer[i] != '\0'; i++)
			{
				while(!(UCSR0A & (1<<UDRE0)));
				UDR0 = tx_buffer[i];
			}
			last_uart_send = get_sysTick();
		}

		dht_counter++;

	} // end while(1)
}