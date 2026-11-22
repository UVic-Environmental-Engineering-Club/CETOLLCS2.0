/*
 * roll_motor.h
 *
 * Roll motor header file
 */

#ifndef INC_ROLL_MOTOR_H_
#define INC_ROLL_MOTOR_H_

#include "main.h"
#include "utils.h"
#include <stdint.h>
#include <stdlib.h>

// Roll Motor Types ---------------------------------------------------------
typedef uint16_t roll_dma_type;
typedef int roll_degree_unit;

// PWM ----------------------------------------------------------------------
#define ROLL_PWM_TIMER htim9
#define ROLL_PWM_TIMER_CHANNEL TIM_CHANNEL_2
#define ROLL_PWM_STEPS (__HAL_TIM_GET_AUTORELOAD(&ROLL_PWM_TIMER) + 1U)

// Direction
#define ROLL_DIRECTION_START MOTOR_DIRECTION_CW
#define ROLL_DIRECTION_DELAY_MS 100U

// Potentiometer calibration: preserved from the old working code -------------
#define ROLL_POT_SAMPLE_SIZE 7U
#define ROLL_POT_SAMPLE_DELAY_MS 2U
#define ROLL_ADC_AT_MIN_DEGREE 720U
#define ROLL_ADC_AT_MAX_DEGREE 3610U

#define ROLL_ADC_MIN 600U
#define ROLL_ADC_MAX 3700U

// Movement -----------------------------------------------------------------
#define ROLL_MOVE_TIMEOUT_MS 10000U
#define ROLL_DUTY_CYCLE_MAX 0.5f
#define ROLL_DUTY_CYCLE_SLOWED 0.25f
#define ROLL_SLOW_DOWN_DIFF 10U
#define ROLL_POSITION_ERROR 2U
#define ROLL_MIN_DEGREE 0U
#define ROLL_MAX_DEGREE 180U

// Global handles  ------------------------
extern TIM_HandleTypeDef htim9;
extern ADC_HandleTypeDef hadc3;

// Functions ----------------------------------------------------------------------------
/*
 * @brief initialize motor (pwm, direction, pot)
 * @param none
 * @retval rm_return enum
 */
motor_result_t roll_init_motor(void);

/*
 * @brief wrapper running rm_set_duty_cycle(0)
 * @param none
 * @retval motor_result_t enum of running rm_set_duty_cycle(0)
 */
motor_result_t roll_stop(void);

/*
 * @brief sets the destination degree for the motor to move to
 * @param roll_degree_unit target degree
 * @retval motor_result_t enum of running rm_set_duty_cycle(0)
 */
motor_result_t roll_set_target(roll_degree_unit target_degree);

/*
 * @brief set stm32 duty cycle
 * @param float duty_cycle: desired duty cycle for pwm motor *RANGE: (0-1)*
 * @retval motor_result_t enum
 */
motor_result_t roll_set_duty_cycle(float duty_cycle);

/*
 * @brief read the pot DMA as a median of values
 * @param result roll_dma_type to store result
 * @retval motor_result_t enum
 */
motor_result_t roll_read_pot_safe(roll_dma_type *result);

/*
 * @brief runs fn rm_read_pot_safe and returns result as degrees
 * @param result roll_degree_unit to store result
 * @retval motor_result_t enum
 */
motor_result_t roll_get_current_degree(roll_degree_unit *result);

/*
 * @brief getter for private target movement variable
 * @param result roll_degree_unit to store result
 * @retval motor_result_t enum
 */
motor_result_t roll_get_current_target(roll_degree_unit *result);

/*
 * @brief main roll task, runs closed loop controller checking current degree, desired degree and going there
 * @param argument is a motor_result_t pointer
 * @retval none
 */
void roll_task(void *argument);

//testing function
motor_result_t roll_move_and_wait(roll_degree_unit target);

#endif /* INC_ROLL_MOTOR_H_ */
