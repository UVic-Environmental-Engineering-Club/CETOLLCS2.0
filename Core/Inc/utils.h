/*
 * utils.h
 *
 *  Created on: Sept 10, 2026
 *      Author: igorc
 */
#ifndef INC_UTILS_H_
#define INC_UTILS_H_

typedef enum {
    MOTOR_STATUS_OK = 0, // Operation completed successfully

    MOTOR_STATUS_INVALID_INPUT, // Invalid pointer, argument, or parameter
    MOTOR_STATUS_OUT_OF_BOUNDS, // Requested value is outside allowed limits
    MOTOR_STATUS_NOT_INITIALIZED, // Motor used before initialization

    MOTOR_STATUS_TIMEOUT, // Motor operation took too long
    MOTOR_STATUS_SENSOR_ERROR, // Invalid or failed position/sensor feedback
    MOTOR_STATUS_DRIVER_ERROR, // Motor driver, PWM, ADC, or HAL failure

    MOTOR_STATUS_POSITION_ERROR, // Motor failed to reach or maintain position, or motor is in a position it should not be in.

    MOTOR_STATUS_INTERNAL_ERROR, // Unexpected software or internal state error

	MOTOR_STATUS_IN_RECOVERY,
	MOTOR_STATUS_IN_EMERGENCY,

	 MOTOR_STATUS_RUNTIME_ERROR, //REMOVE LATER

} motor_result_t;

typedef enum {
    MOTOR_DIRECTION_CW,
    MOTOR_DIRECTION_CCW,
    MOTOR_DIRECTION_FORWARD,
    MOTOR_DIRECTION_BACKWARD,
} motor_direction_t;

typedef enum {
    MOTOR_STATE_UNINITIALIZED,
    MOTOR_STATE_INITIALIZING, //homing and such
    MOTOR_STATE_READY,
    MOTOR_STATE_MOVING,
    MOTOR_STATE_RECOVERY,
    MOTOR_STATE_EMERGENCY,
} motor_states_t;

typedef enum {
    MOTOR_VALUE_NOT_INITIALIZED = -1,
    MOTOR_VALUE_INITIALIZED = 1,
    MOTOR_VALUE_BAD_VALUE = -2,
    MOTOR_VALUE_SIGNAL_READY = 3,
    MOTOR_VALUE_SIGNAL_NOT_READY = 4,
} motor_values_t;

#endif /* INC_UTILS_H_ */
