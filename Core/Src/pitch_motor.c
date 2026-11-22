/*
 * pitch_motor.c
 *
 * FreeRTOS controller for the pitch linear stepper motor.
 */
#include "pitch_motor.h"
#include "FreeRTOS.h"
#include "task.h"
#include <stdbool.h>
#include <stdlib.h>

// Private variables --------------------------------------------------------
static volatile pitch_step_unit pitch_current_steps = 0;
static volatile pitch_step_unit pitch_target_steps = 0;
static volatile pitch_distance_unit pitch_current_target = MOTOR_VALUE_NOT_INITIALIZED;
static volatile motor_direction_t pitch_direction = MOTOR_DIRECTION_FORWARD;
static volatile bool pitch_pwm_running = false;
static volatile bool pitch_target_reached = false;
static volatile bool pitch_homing = false;
static volatile motor_states_t pitch_state = MOTOR_STATE_UNINITIALIZED;

// Private function prototypes ---------------------------------------------
static motor_result_t pitch_set_direction(motor_direction_t direction);
static bool pitch_check_home_switch(void);
static pitch_step_unit pitch_mm_to_steps(pitch_distance_unit distance_mm);
static uint32_t pitch_get_timer_clock_hz(void);
static uint32_t pitch_calculate_step_frequency(
    pitch_step_unit moved_steps,
    pitch_step_unit remaining_steps
);
static motor_result_t pitch_start_pulses(void);

// Private functions --------------------------------------------------------

static motor_result_t pitch_set_direction(motor_direction_t direction){
    switch (direction)
    {
        case MOTOR_DIRECTION_FORWARD:
            HAL_GPIO_WritePin(
                Pitch_DIR_GPIO_Port,
                Pitch_DIR_Pin,
                PITCH_FORWARD_PIN_STATE
            );
            break;
        case MOTOR_DIRECTION_BACKWARD:
            HAL_GPIO_WritePin(
                Pitch_DIR_GPIO_Port,
                Pitch_DIR_Pin,
                PITCH_BACKWARD_PIN_STATE
            );
            break;
        default:
            return MOTOR_STATUS_INVALID_INPUT;
    }
    pitch_direction = direction;
    return MOTOR_STATUS_OK;
}

static void pitch_turn_on(void){ //set enabled pin
	HAL_GPIO_WritePin(Pitch_EN_GPIO_Port, Pitch_EN_Pin, GPIO_PIN_RESET);
}

static void pitch_turn_off(void){ //reset enabled pin
	 HAL_GPIO_WritePin(Pitch_EN_GPIO_Port, Pitch_EN_Pin, GPIO_PIN_SET);
}

static bool pitch_check_home_switch(void){ //check if the home switch is on or off VERIFY POLARITY
    return HAL_GPIO_ReadPin(Pitch_SW_GPIO_Port, Pitch_SW_Pin) == GPIO_PIN_SET;
}

static pitch_step_unit pitch_mm_to_steps(pitch_distance_unit distance_mm){
    return distance_mm * (pitch_step_unit)PITCH_STEPS_PER_MM;
}

static uint32_t pitch_get_timer_clock_hz(void){
    uint32_t timer_clock_hz = HAL_RCC_GetPCLK1Freq();
    //STM32F4 timers receive 2 x PCLK when the APB prescaler is not 1
    if ((RCC->CFGR & RCC_CFGR_PPRE1) != 0U){
        timer_clock_hz *= 2U;
    }
    return timer_clock_hz;
}

//decides the frequency for acceleration/deceleration

static uint32_t pitch_calculate_step_frequency( pitch_step_unit steps_from_start, pitch_step_unit steps_to_target){
    const pitch_step_unit ramp_steps =
        (pitch_step_unit)PITCH_RAMP_DISTANCE_MM * (pitch_step_unit)PITCH_STEPS_PER_MM;
    //if we are not past halfway the speed is limited by the distance traveled and vice versa
    pitch_step_unit steps_to_nearest_end = steps_from_start;
    if (steps_to_target < steps_to_nearest_end){
        steps_to_nearest_end = steps_to_target;
    }
    if (steps_to_nearest_end >= ramp_steps){
        return PITCH_MAX_STEP_FREQUENCY_HZ;
    }
    return PITCH_MIN_STEP_FREQUENCY_HZ +
        (uint32_t)(
            ((uint64_t)(PITCH_MAX_STEP_FREQUENCY_HZ - PITCH_MIN_STEP_FREQUENCY_HZ) *
             (uint32_t)steps_to_nearest_end) /
            (uint32_t)ramp_steps
        );
}

static motor_result_t pitch_start_pulses(void){
    __HAL_TIM_SET_COUNTER(&PITCH_STEP_TIMER, 0U);
    HAL_TIM_GenerateEvent( &PITCH_STEP_TIMER, TIM_EVENTSOURCE_UPDATE);
    __HAL_TIM_CLEAR_FLAG(
        &PITCH_STEP_TIMER,
        TIM_FLAG_CC1 | TIM_FLAG_UPDATE
    );
    if (HAL_TIM_PWM_Start_IT(&PITCH_STEP_TIMER, PITCH_STEP_TIMER_CHANNEL) != HAL_OK){
        return MOTOR_STATUS_RUNTIME_ERROR;
    }
    pitch_pwm_running = true;
    return MOTOR_STATUS_OK;
}

/* Public functions ---------------------------------------------------------*/

motor_result_t pitch_init_motor(void){
    motor_result_t result;
    pitch_state = MOTOR_STATE_INITIALIZING;
    result = pitch_stop();
    if (result != MOTOR_STATUS_OK){
        pitch_state = MOTOR_STATE_UNINITIALIZED;
        return result;
    }
    result = pitch_set_direction(PITCH_HOME_DIRECTION);
    if (result != MOTOR_STATUS_OK){
        pitch_state = MOTOR_STATE_UNINITIALIZED;
        return result;
    }
    pitch_turn_on();
    vTaskDelay(pdMS_TO_TICKS(10));
    result = pitch_home();
    if (result != MOTOR_STATUS_OK){
        return result;
    }
    pitch_state = MOTOR_STATE_READY;
    return MOTOR_STATUS_OK;
}

motor_result_t pitch_stop(void){
    HAL_StatusTypeDef hal_status = HAL_OK;
    if (pitch_pwm_running){
        hal_status = HAL_TIM_PWM_Stop_IT(
            &PITCH_STEP_TIMER,
            PITCH_STEP_TIMER_CHANNEL
        );
    }
    pitch_pwm_running = false;
    __HAL_TIM_SET_COMPARE(&PITCH_STEP_TIMER, PITCH_STEP_TIMER_CHANNEL, 0U);
    return (hal_status == HAL_OK) ? MOTOR_STATUS_OK : MOTOR_STATUS_RUNTIME_ERROR;
}

motor_result_t pitch_set_step_frequency(uint32_t frequency_hz){
    uint32_t timer_clock_hz;
    uint32_t period_ticks;
    if ((frequency_hz < PITCH_MIN_STEP_FREQUENCY_HZ) ||
        (frequency_hz > PITCH_MAX_STEP_FREQUENCY_HZ)){
        return MOTOR_STATUS_OUT_OF_BOUNDS;
    }
    timer_clock_hz = pitch_get_timer_clock_hz();
    period_ticks = timer_clock_hz / frequency_hz;
    if (period_ticks < 2U){
        return MOTOR_STATUS_OUT_OF_BOUNDS;
    }
    __HAL_TIM_SET_AUTORELOAD(&PITCH_STEP_TIMER, period_ticks - 1U);
    __HAL_TIM_SET_COMPARE(
        &PITCH_STEP_TIMER,
        PITCH_STEP_TIMER_CHANNEL,
        period_ticks / 2U
    );
    return MOTOR_STATUS_OK;
}

motor_result_t pitch_home(void){
    motor_result_t result;
    bool switch_confirmed = false;
    if ((pitch_state == MOTOR_STATE_MOVING) ||
        (pitch_state == MOTOR_STATE_EMERGENCY)){
        return MOTOR_STATUS_RUNTIME_ERROR;
    }
    pitch_state = MOTOR_STATE_INITIALIZING;
    pitch_turn_on();
    result = pitch_set_direction(PITCH_HOME_DIRECTION);
    if (result != MOTOR_STATUS_OK){
        pitch_enter_recovery(result);
        return result;
    }
    result = pitch_set_step_frequency(PITCH_HOME_STEP_FREQUENCY_HZ);
    if (result != MOTOR_STATUS_OK){
        pitch_enter_recovery(result);
        return result;
    }
    pitch_homing = true;
    while (!switch_confirmed){
        if (!pitch_check_home_switch()){
        	result = pitch_set_step_frequency(PITCH_HOME_STEP_FREQUENCY_HZ);
        	if (result == MOTOR_STATUS_OK) {
        	    result = pitch_start_pulses();
        	}

            while (!pitch_check_home_switch()){
                // TODO: Add a homing timeout, stall detection, task ownership, and a complete asynchronous emergency-exit policy.
                if ((pitch_state == MOTOR_STATE_RECOVERY) ||
                    (pitch_state == MOTOR_STATE_EMERGENCY)){
                    pitch_homing = false;
                    (void)pitch_stop();
                    return MOTOR_STATUS_RUNTIME_ERROR;
                }
                vTaskDelay(pdMS_TO_TICKS(10));
            }
            result = pitch_stop();
            if (result != MOTOR_STATUS_OK){
                pitch_homing = false;
                pitch_enter_recovery(result);
                return result;
            }

        }
        vTaskDelay(pdMS_TO_TICKS(10));
        switch_confirmed = pitch_check_home_switch();
    }
    pitch_homing = false;
    pitch_current_steps = 0;
    pitch_target_steps = 0;
    pitch_current_target = MOTOR_VALUE_NOT_INITIALIZED;
    pitch_target_reached = true;
    pitch_state = MOTOR_STATE_READY;
    return MOTOR_STATUS_OK;
}

motor_result_t pitch_get_current_position(pitch_distance_unit *result){
    if (result == NULL){
        return MOTOR_STATUS_INVALID_INPUT;
    }
    *result = (pitch_distance_unit)(pitch_current_steps / (pitch_step_unit)PITCH_STEPS_PER_MM);
    return MOTOR_STATUS_OK;
}

motor_states_t pitch_get_state(void){
    return pitch_state;
}

void pitch_enter_recovery(motor_result_t fault_type){
    (void)fault_type;
    (void)pitch_stop();
    pitch_turn_off();
    pitch_state = MOTOR_STATE_RECOVERY;
    // TODO: Define recovery logging, retry, re-homing, and escalation policy
}

void pitch_enter_emergency(){
    (void)pitch_stop();
    pitch_turn_off();
    pitch_state = MOTOR_STATE_EMERGENCY;
    // TODO: Define emergency notification, latching, and reset policy.
}

motor_result_t pitch_set_target(pitch_distance_unit target_position_mm){
    if ((target_position_mm < PITCH_MIN_POSITION_MM) ||
        (target_position_mm > PITCH_MAX_POSITION_MM)){
        return MOTOR_STATUS_OUT_OF_BOUNDS;
    }
    if ((pitch_state != MOTOR_STATE_READY) &&
        (pitch_state != MOTOR_STATE_MOVING)){
        return MOTOR_STATUS_RUNTIME_ERROR;
    }
    pitch_current_target = target_position_mm;
    return MOTOR_STATUS_OK;
}

void pitch_task(void *argument){
    motor_result_t *result = (motor_result_t *)argument;
    *result = MOTOR_STATUS_OK;
    pitch_step_unit start_steps = pitch_current_steps;
    pitch_step_unit remaining_steps;
    pitch_step_unit moved_steps;
    pitch_step_unit requested_target_steps;
    uint32_t requested_frequency;
    uint32_t active_frequency = 0U;
    motor_direction_t desired_direction;
    if (pitch_state != MOTOR_STATE_READY){
        *result = MOTOR_STATUS_NOT_INITIALIZED;
        vTaskDelete(NULL);
        return;
    }
    while (1){
        vTaskDelay(pdMS_TO_TICKS(10));
        if ((pitch_state == MOTOR_STATE_RECOVERY) ||
            (pitch_state == MOTOR_STATE_EMERGENCY)){
            *result = MOTOR_STATUS_IN_RECOVERY;
            break;
        }
        if (pitch_current_target != MOTOR_VALUE_NOT_INITIALIZED){
            requested_target_steps = pitch_mm_to_steps(pitch_current_target); //get amount of steps needed
            // A new target replaces the previous move.
            if (requested_target_steps != pitch_target_steps){//check if value is new, if so stop and reset
                *result = pitch_stop();
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
                pitch_target_steps = requested_target_steps;
                start_steps = pitch_current_steps;
                active_frequency = 0U;
            }
            if (pitch_current_steps == pitch_target_steps){ //check if we have arrived
                *result = pitch_stop();
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
                pitch_target_reached = true;
                pitch_current_target = MOTOR_VALUE_NOT_INITIALIZED;
                pitch_state = MOTOR_STATE_READY;
                continue;
            }

            desired_direction = (pitch_target_steps > pitch_current_steps)
                ? MOTOR_DIRECTION_FORWARD
                : MOTOR_DIRECTION_BACKWARD;
            if (desired_direction != pitch_direction){ //stop and change direction if needed
                *result = pitch_stop();
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
                *result = pitch_set_direction(desired_direction);
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
            }

            if (!pitch_pwm_running){
                pitch_turn_on();
                pitch_target_reached = false;
                pitch_state = MOTOR_STATE_MOVING;
                *result = pitch_set_step_frequency(PITCH_MIN_STEP_FREQUENCY_HZ);
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
                active_frequency = PITCH_MIN_STEP_FREQUENCY_HZ;
                *result = pitch_start_pulses();
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
            }

            remaining_steps = (pitch_step_unit)abs(pitch_target_steps - pitch_current_steps);
            moved_steps = (pitch_step_unit)abs(pitch_current_steps - start_steps);
            requested_frequency = pitch_calculate_step_frequency(
                moved_steps,
                remaining_steps
            );
            if (requested_frequency != active_frequency){
                *result = pitch_set_step_frequency(requested_frequency);
                if (*result != MOTOR_STATUS_OK){
                    break;
                }
                active_frequency = requested_frequency;
            }
        }
    }
    pitch_current_target = MOTOR_VALUE_NOT_INITIALIZED;
    (void)pitch_stop();
    if (*result != MOTOR_STATUS_OK){
        pitch_enter_recovery(*result);
    }
    vTaskDelete(NULL);
}

void pitch_handle_pwm_pulse_finished(TIM_HandleTypeDef *htim){
    if ((htim != &PITCH_STEP_TIMER) ||
        (htim->Channel != HAL_TIM_ACTIVE_CHANNEL_1) ||
        !pitch_pwm_running){
        return;
    }
    if (pitch_homing){
        return;
    }
    if (pitch_direction == MOTOR_DIRECTION_FORWARD){
        pitch_current_steps++;
    }
    else if ((pitch_direction == MOTOR_DIRECTION_BACKWARD) &&
             (pitch_current_steps > 0)){
        pitch_current_steps--;
    }
    if (pitch_current_steps == pitch_target_steps){
        // Stop in the ISR so no extra STEP pulses are generated
        (void)HAL_TIM_PWM_Stop_IT(
            &PITCH_STEP_TIMER,
            PITCH_STEP_TIMER_CHANNEL
        );
        pitch_pwm_running = false;
        pitch_target_reached = true;
    }
    /* Declare the following in main.c later to run interupt handeling
    void HAL_TIM_PWM_PulseFinishedCallback(TIM_HandleTypeDef *htim){
        pitch_handle_pwm_pulse_finished(htim);
    }
    */
}

//testing function to wait untill commands are finsihed
motor_result_t pitch_move_and_wait(pitch_distance_unit target)
{
    motor_result_t result = pitch_set_target(target);

    if (result != MOTOR_STATUS_OK) {
        return result;
    }

    TickType_t start = xTaskGetTickCount();

    while ((xTaskGetTickCount() - start) <
           pdMS_TO_TICKS(30000)) {

        pitch_distance_unit position;

        result = pitch_get_current_position(&position);

        if (result != MOTOR_STATUS_OK) {
            return result;
        }

        motor_states_t state = pitch_get_state();

        if (state == MOTOR_STATE_RECOVERY ||
            state == MOTOR_STATE_EMERGENCY) {
            return MOTOR_STATUS_RUNTIME_ERROR;
        }

        if (position == target &&
            state == MOTOR_STATE_READY) {
            return MOTOR_STATUS_OK;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    // Timeout: enter recovery so the controller
    // does not restart the unfinished movement.
    pitch_enter_recovery(MOTOR_STATUS_RUNTIME_ERROR);

    return MOTOR_STATUS_RUNTIME_ERROR;
}
