/*
 * roll_motor.c
 *
 * Roll motor source file
 */

#include "roll_motor.h"
#include <stdbool.h>
#include <stdlib.h>

#include "FreeRTOS.h"
#include "task.h"

// Private variables --------------------------------------------------------
static volatile roll_dma_type roll_adc_buffer[1];
static bool roll_initialized = false;
static motor_direction_t roll_direction = ROLL_DIRECTION_START;
static volatile motor_states_t roll_state = MOTOR_STATE_UNINITIALIZED;

static volatile int roll_current_target = MOTOR_VALUE_NOT_INITIALIZED;

// Private functions --------------------------------------------------------
static motor_result_t roll_set_direction(motor_direction_t direction){
    switch (direction)
    {
        case MOTOR_DIRECTION_CW:
            HAL_GPIO_WritePin(Roll_DIR_GPIO_Port, Roll_DIR_Pin, GPIO_PIN_RESET);
            break;
        case MOTOR_DIRECTION_CCW:
            HAL_GPIO_WritePin(Roll_DIR_GPIO_Port, Roll_DIR_Pin, GPIO_PIN_SET);
            break;
        default:
            return MOTOR_STATUS_INVALID_INPUT;
    }

    roll_direction = direction;
    return MOTOR_STATUS_OK;
}

// Public functions ---------------------------------------------------------
motor_result_t roll_init_motor(void){
    motor_result_t result;
    roll_degree_unit current_degree;
    HAL_StatusTypeDef adc_status;
    uint32_t interrupt_state;

    if (roll_initialized){
        return MOTOR_STATUS_INTERNAL_ERROR; // initialize only once
    }


    result = roll_stop();
    if (result != MOTOR_STATUS_OK){
           roll_state = MOTOR_STATE_UNINITIALIZED;
           return result;
       }
    HAL_TIM_GenerateEvent(&ROLL_PWM_TIMER, TIM_EVENTSOURCE_UPDATE);

    result = roll_set_direction(ROLL_DIRECTION_START);
    if (result != MOTOR_STATUS_OK){
        return result;
    }

    if (HAL_TIM_PWM_Start(&ROLL_PWM_TIMER, ROLL_PWM_TIMER_CHANNEL) != HAL_OK){
        return MOTOR_STATUS_DRIVER_ERROR;
    }

    roll_adc_buffer[0] = 0U;
    interrupt_state = __get_PRIMASK();
    __disable_irq(); // Block interrupts ----------------------------------
    adc_status = HAL_ADC_Start_DMA(
    		&hadc3,
			(uint32_t *)roll_adc_buffer,
			1U
	);
    __HAL_DMA_DISABLE_IT( //force DMA to not cause interrupts
    		hadc3.DMA_Handle,
			DMA_IT_HT | DMA_IT_TC
	);
    __set_PRIMASK(interrupt_state); // UnBlock interrupts ------------------

    if (adc_status != HAL_OK){
        (void)HAL_ADC_Stop_DMA(&hadc3);
        return MOTOR_STATUS_DRIVER_ERROR;
    }

    vTaskDelay(pdMS_TO_TICKS(20)); // allow the first ADC conversions to finish
    roll_initialized = true;
    result = roll_get_current_degree(&current_degree);
    if (result != MOTOR_STATUS_OK){
        roll_initialized = false;
        (void)HAL_ADC_Stop_DMA(&hadc3);
        return result;
    }

    return MOTOR_STATUS_OK;
}

motor_result_t roll_stop(void){
    return roll_set_duty_cycle(0.0f);
}

motor_result_t roll_set_target(roll_degree_unit target_degree){
	if ((target_degree < ROLL_MIN_DEGREE) || (target_degree > ROLL_MAX_DEGREE)){
		return MOTOR_STATUS_OUT_OF_BOUNDS;
	}

	if (!roll_initialized){
		return MOTOR_STATUS_NOT_INITIALIZED;
	}

	roll_current_target = target_degree;

	return MOTOR_STATUS_OK;
}

motor_result_t roll_set_duty_cycle(float duty_cycle){
    if (!((duty_cycle >= 0.0f) && (duty_cycle <= 1.0f))){
        return MOTOR_STATUS_OUT_OF_BOUNDS;
    }

    if (!roll_initialized && (duty_cycle != 0.0f)){
        return MOTOR_STATUS_NOT_INITIALIZED;
    }

    __HAL_TIM_SET_COMPARE(
        &ROLL_PWM_TIMER,
        ROLL_PWM_TIMER_CHANNEL,
        (uint32_t)(ROLL_PWM_STEPS * (1.0f - duty_cycle))
    );
    return MOTOR_STATUS_OK;
}

motor_result_t roll_read_pot_safe(roll_dma_type *result){
    roll_dma_type samples[ROLL_POT_SAMPLE_SIZE];

    if (result == NULL){
        return MOTOR_STATUS_INVALID_INPUT;
    }
    if (!roll_initialized){
        return MOTOR_STATUS_NOT_INITIALIZED;
    }

    for (uint32_t i = 0U; i < ROLL_POT_SAMPLE_SIZE; i++){
        samples[i] = roll_adc_buffer[0];
        vTaskDelay(pdMS_TO_TICKS(ROLL_POT_SAMPLE_DELAY_MS));
    }

    if (HAL_ADC_GetError(&hadc3) != HAL_ADC_ERROR_NONE){
        return MOTOR_STATUS_DRIVER_ERROR;
    }

    // Bubble sort, from smallest to largest.
    for (uint32_t i = 0U; i < (ROLL_POT_SAMPLE_SIZE - 1U); i++){
        for (uint32_t j = 0U; j < (ROLL_POT_SAMPLE_SIZE - 1U - i); j++){
            if (samples[j] > samples[j + 1U]){
                roll_dma_type temp = samples[j];
                samples[j] = samples[j + 1U];
                samples[j + 1U] = temp;
            }
        }
    }

    roll_dma_type median = samples[ROLL_POT_SAMPLE_SIZE / 2U];

    if ((median < ROLL_ADC_MIN) || (median > ROLL_ADC_MAX)){
    	return MOTOR_STATUS_SENSOR_ERROR;
    }


    *result = median;
    return MOTOR_STATUS_OK;
}

motor_result_t roll_get_current_degree(roll_degree_unit *result){
    roll_dma_type current_pot;
    motor_result_t status;

    if (result == NULL){
        return MOTOR_STATUS_INVALID_INPUT;
    }

    status = roll_read_pot_safe(&current_pot);
    if (status != MOTOR_STATUS_OK){
        return status;
    }

    *result = ROLL_MIN_DEGREE +
        (((int)current_pot - ROLL_ADC_AT_MIN_DEGREE) *
         (ROLL_MAX_DEGREE - ROLL_MIN_DEGREE)) /
        (ROLL_ADC_AT_MAX_DEGREE - ROLL_ADC_AT_MIN_DEGREE);
    return MOTOR_STATUS_OK;
}

void roll_task(void *argument){
	motor_result_t* result = (motor_result_t*)argument;
	*result = MOTOR_STATUS_OK;

	int32_t difference = 0;
	float duty_cycle;
	roll_degree_unit current_degree;

	if (!roll_initialized){
		*result = MOTOR_STATUS_NOT_INITIALIZED;
		vTaskDelete(NULL);
		return;
	}

	while(1){
		vTaskDelay(pdMS_TO_TICKS(10));
		if(roll_current_target != MOTOR_VALUE_NOT_INITIALIZED){ //there is a target degree
			*result = roll_get_current_degree(&current_degree); //update degree
			if (*result != MOTOR_STATUS_OK){
				break;
			}

			difference = roll_current_target - current_degree;
			if(abs(difference) <= ROLL_POSITION_ERROR){ //arrived
				(void)roll_stop();
				taskENTER_CRITICAL();
				roll_current_target = MOTOR_VALUE_NOT_INITIALIZED;
				taskEXIT_CRITICAL();
				continue;
			}

			motor_direction_t desired_direction = (difference > 0)
			        ? MOTOR_DIRECTION_CCW
			        : MOTOR_DIRECTION_CW;
			if (desired_direction != roll_direction) {
				(void)roll_stop();
				vTaskDelay(pdMS_TO_TICKS(ROLL_DIRECTION_DELAY_MS)); // coast before changing direction
				*result = roll_set_direction(desired_direction);
			}
			if (*result != MOTOR_STATUS_OK){
				break;
			}

			duty_cycle = ROLL_DUTY_CYCLE_MAX;
			if (abs(difference) <= ROLL_SLOW_DOWN_DIFF){ //check if we need to slow down
				duty_cycle = ROLL_DUTY_CYCLE_SLOWED;
			}

			*result = roll_set_duty_cycle(duty_cycle);
			if (*result != MOTOR_STATUS_OK){
				break;
			}

		}
	}
	roll_current_target = MOTOR_VALUE_NOT_INITIALIZED;
	(void)roll_stop();

	vTaskDelete(NULL);
}

//Testing function to make a call to move to certain position and wait
motor_result_t roll_move_and_wait(roll_degree_unit target)
{
    motor_result_t result = roll_set_target(target);

    if (result != MOTOR_STATUS_OK) {
        return result;
    }

    TickType_t start = xTaskGetTickCount();

    while ((xTaskGetTickCount() - start) <
           pdMS_TO_TICKS(10000)) {

        roll_degree_unit position;

        result = roll_get_current_degree(&position);

        if (result != MOTOR_STATUS_OK) {
            return result;
        }

        if (abs((int)target - (int)position) <=
            ROLL_POSITION_ERROR) {
            return MOTOR_STATUS_OK;
        }

        vTaskDelay(pdMS_TO_TICKS(10));
    }

    (void)roll_stop();
    return MOTOR_STATUS_RUNTIME_ERROR;
}

