#ifndef KEY_LOCK_H
#define KEY_LOCK_H

#include <stdbool.h>
#include <stdint.h>

/**
 * @brief Set auto-lock idle timeout.
 * @param sec Seconds; 0 disables auto-lock.
 */
void key_lock_set_timeout_sec(uint16_t sec);

/**
 * @brief Get auto-lock idle timeout.
 * @return Seconds; 0 if disabled.
 */
uint16_t key_lock_get_timeout_sec(void);

/**
 * @brief Reset idle timer when unlocked (normal key activity).
 */
void key_lock_on_activity(void);

/**
 * @brief Key pressed while locked — show unlock tip for 2s (wrong/short keys).
 */
void key_lock_on_locked_key(void);

/**
 * @brief Whether keys are locked.
 * @return true if locked.
 */
bool key_lock_is_locked(void);

/**
 * @brief Poll tip timeout, auto-lock, and long-press A unlock. Call under LVGL lock.
 * @return true once when unlock completes.
 */
bool key_lock_tick(void);

#endif /* KEY_LOCK_H */
