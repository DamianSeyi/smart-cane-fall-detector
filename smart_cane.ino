#include <math.h>

// 1. PIN DEFINITIONS
const int X_PIN = A0;
const int Y_PIN = A1;
const int Z_PIN = A2;

const int LED_PIN = 7;
const int BUZZER_PIN = 8;
const int SOS_PIN = 2;

// 2. FALL DETECTION SETTINGS
const float FREE_FALL_THRESHOLD_G = 0.5;
const float IMPACT_THRESHOLD_G = 2.0;
const float STILLNESS_MIN_G = 0.8;
const float STILLNESS_MAX_G = 1.2;

// Five seconds allows time for manually turning the potentiometers during simulation.
// Real hardware should use a shorter, calibrated interval, with approximately 500 ms as an initial testing value
// Real hardware should also require free fall to persist for approximately 100 ms before accepting the event
// This minimum duration check is not implemented here

const unsigned long FREE_FALL_TO_IMPACT_TIMEOUT_MS = 5000UL;
const unsigned long STILLNESS_DELAY_MS = 2000UL;
const unsigned long POST_IMPACT_TIMEOUT_MS = 10000UL;


// 3. SENSOR SETTINGS
const float ANALOG_MIDPOINT = 512.0;
const float ANALOG_READINGS_PER_G = 100.0;
const unsigned long SAMPLE_MS = 20UL;
const bool DEBUG_SENSOR_READINGS = false;

// 4. ALERT SETTINGS
const int BUZZER_FREQUENCY_HZ = 1200;
const unsigned long ALERT_ON_TIME_MS = 500UL;
const unsigned long ALERT_CYCLE_MS = 1000UL;
const unsigned long SOS_DEBOUNCE_MS = 30UL;
const unsigned long SOS_CANCEL_HOLD_MS = 3000UL;

// 5. GLOBAL VARIABLES
bool alertActive = false;
bool alertOutputOn = false;
unsigned long alertStartTime = 0UL;
bool cancelHoldTiming = false;
unsigned long cancelHoldStartTime = 0UL;
unsigned long lastSampleTime = 0UL;
float latestAccMag = 1.0;

// 6. SOS BUTTON VARIABLES
int lastSosReading = HIGH;
int stableSosState = HIGH;
unsigned long lastDebounceTime = 0UL;

// 7. STATE MACHINE DEFINITIONS
enum State {
  STATE_MONITORING,
  STATE_FREE_FALL_DETECTED,
  STATE_IMPACT_DETECTED
};

enum AlertRequest {
  ALERT_NONE,
  ALERT_MANUAL_SOS,
  ALERT_FALL_CONFIRMED
};

struct DetectorData {
  State state;
  unsigned long freeFallTime;
  unsigned long impactTime;
  unsigned long stillnessStartTime;
  bool stillnessTiming;
};

struct DetectorResult {
  State oldState;
  State newState;
  AlertRequest alertRequest;
  bool stillnessStarted;
  bool stillnessInterrupted;
  bool freeFallTimedOut;
  bool postImpactTimedOut;
};

DetectorData detector = {
  STATE_MONITORING,
  0UL,
  0UL,
  0UL,
  false
};

// 8. FUNCTION DECLARATIONS
float readSimulatedAccelerometer();
bool updateSosButton(unsigned long now);
void resetDetector(DetectorData &data);
DetectorResult updateFallDetector(
  DetectorData &data,
  float accMag,
  bool sosPressed,
  unsigned long now
);
void handleDetectorResult(
  const DetectorResult &result,
  unsigned long now
);
void triggerAlert(
  const __FlashStringHelper *reason,
  unsigned long now
);
void clearAlert();
void updateAlertOutputs(unsigned long now);

// 9. SETUP
void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(SOS_PIN, INPUT_PULLUP);
  digitalWrite(LED_PIN, LOW);
  lastSampleTime = millis();
  Serial.println(F("Smart Cane Initialized."));
  Serial.println(F("State Machine Fall Detection Enabled."));
  Serial.println(F("------------------------------------"));
  Serial.println(F("BEFORE TESTING:"));
  Serial.println(F("Set X=512, Y=512, Z=612 first."));
  Serial.println(F("This represents normal resting acceleration."));
  Serial.println(F("------------------------------------"));
  Serial.println(F("TEST SEQUENCE:"));
  Serial.println(F("1. Rest: X=512, Y=512, Z=612"));
  Serial.println(F("2. Free fall: X=512, Y=512, Z=512"));
  Serial.println(F("3. Impact: X=1023, Y=512, Z=612"));
  Serial.println(F("4. Stillness: X=612, Y=512, Z=512"));
  Serial.println(F("------------------------------------"));
  Serial.println(F("SOS button triggers an immediate alert."));
}

// 10. MAIN LOOP
void loop() {
  unsigned long now = millis();
  // Check SOS before processing fall detection
  bool sosPressEvent = updateSosButton(now);
  // Handle an existing emergency alert
  if (alertActive) {
    // A new SOS press starts the cancellation timer
    // The original SOS press cannot cancel its own alert
    if (sosPressEvent) {
      cancelHoldTiming = true;
      cancelHoldStartTime = now;
      Serial.println(F("New SOS press detected during alert."));
      Serial.print(F("Hold for "));
      Serial.print(SOS_CANCEL_HOLD_MS / 1000UL);
      Serial.println(F(" seconds to cancel."));
    }

    if (cancelHoldTiming) {
      if (stableSosState == HIGH) {
        cancelHoldTiming = false;
        Serial.println(F("Cancellation interrupted."));
      } else if (
        now - cancelHoldStartTime >= SOS_CANCEL_HOLD_MS
      ) {
        clearAlert();
      }
    }
    updateAlertOutputs(now);
    return;
  }

  // Process a new manual SOS press
  if (sosPressEvent) {
    DetectorResult result = updateFallDetector(
      detector,
      latestAccMag,
      true,
      now
    );
    handleDetectorResult(result, now);
  }

  // Read sensors at a fixed 20 ms interval
  if (!alertActive && now - lastSampleTime >= SAMPLE_MS) {
    lastSampleTime = now;
    latestAccMag = readSimulatedAccelerometer();
    DetectorResult result = updateFallDetector(
      detector,
      latestAccMag,
      false,
      now
    );
    handleDetectorResult(result, now);
  }
  // Update alert outputs when an alert is active
  if (alertActive) {
    updateAlertOutputs(now);
  }
}

// 11. SIMULATED ACCELEROMETER
float readSimulatedAccelerometer() {

  int rawX = analogRead(X_PIN);
  int rawY = analogRead(Y_PIN);
  int rawZ = analogRead(Z_PIN);
  float xG = (rawX - ANALOG_MIDPOINT) / ANALOG_READINGS_PER_G;
  float yG = (rawY - ANALOG_MIDPOINT) / ANALOG_READINGS_PER_G;
  float zG = (rawZ - ANALOG_MIDPOINT) / ANALOG_READINGS_PER_G;
  float accMag = sqrt(
    xG * xG +
    yG * yG +
    zG * zG
  );

  // Print sensor readings only when debugging is enabled
  if (DEBUG_SENSOR_READINGS) {
    Serial.print(F("X: "));
    Serial.print(xG, 2);
    Serial.print(F(" | Y: "));
    Serial.print(yG, 2);
    Serial.print(F(" | Z: "));
    Serial.print(zG, 2);
    Serial.print(F(" | Magnitude: "));
    Serial.println(accMag, 2);
  }
  return accMag;
}

// 12. SOS BUTTON DEBOUNCING
bool updateSosButton(unsigned long now) {
  int reading = digitalRead(SOS_PIN);
  if (reading != lastSosReading) {
    lastSosReading = reading;
    lastDebounceTime = now;
  }
  if (now - lastDebounceTime >= SOS_DEBOUNCE_MS) {
    if (reading != stableSosState) {
      stableSosState = reading;
      // Return true only when the button is pressed
      if (stableSosState == LOW) {
        return true;
      }
    }
  }
  return false;
}

// 13. RESET STATE MACHINE
void resetDetector(DetectorData &data) {
  data.state = STATE_MONITORING;
  data.freeFallTime = 0UL;
  data.impactTime = 0UL;
  data.stillnessStartTime = 0UL;
  data.stillnessTiming = false;
}

// 14. FALL DETECTION STATE MACHINE
DetectorResult updateFallDetector(
  DetectorData &data,
  float accMag,
  bool sosPressed,
  unsigned long now
) {
  DetectorResult result;
  result.oldState = data.state;
  result.newState = data.state;
  result.alertRequest = ALERT_NONE;
  result.stillnessStarted = false;
  result.stillnessInterrupted = false;
  result.freeFallTimedOut = false;
  result.postImpactTimedOut = false;


  // Manual SOS has priority over automatic detection
  if (sosPressed) {
    resetDetector(data);
    result.newState = data.state;
    result.alertRequest = ALERT_MANUAL_SOS;
    return result;
  }

  // Process the current state
  switch (data.state) {

    // STATE 1: NORMAL MONITORING
    case STATE_MONITORING:  // Looks for a free-fall event

      if (accMag < FREE_FALL_THRESHOLD_G) {
        data.state = STATE_FREE_FALL_DETECTED;
        data.freeFallTime = now;
      }
      break;

    // STATE 2: FREE FALL DETECTED
    case STATE_FREE_FALL_DETECTED:

      // Abandons the sequence if impact does not occur within the configured time limit
      if (
        now - data.freeFallTime >=
        FREE_FALL_TO_IMPACT_TIMEOUT_MS
      ) {
        resetDetector(data);
        result.freeFallTimedOut = true;

      }

      // Look for a high-impact event
      else if (accMag > IMPACT_THRESHOLD_G) {
        data.state = STATE_IMPACT_DETECTED;
        data.impactTime = now;
        data.stillnessTiming = false;
      }
      break;

    // STATE 3: IMPACT DETECTED
    case STATE_IMPACT_DETECTED:

      // Apply the post-impact timeout only while waiting for the first period of stillness to begin
      // Once stillness starts, allow its timer to finish
      if (
        !data.stillnessTiming &&
        now - data.impactTime >= POST_IMPACT_TIMEOUT_MS
      ) {
        resetDetector(data);
        result.postImpactTimedOut = true;
      }

      // Check whether acceleration is within the configured stillness range
      else if (
        accMag >= STILLNESS_MIN_G &&
        accMag <= STILLNESS_MAX_G
      ) {

        // Start the stillness timer
        if (!data.stillnessTiming) {
          data.stillnessTiming = true;
          data.stillnessStartTime = now;
          result.stillnessStarted = true;
        }

        // Confirm the fall after continuous stillness
        else if (
          now - data.stillnessStartTime >= STILLNESS_DELAY_MS
        ) {
          result.alertRequest = ALERT_FALL_CONFIRMED;
          resetDetector(data);
        }
      }

      // Movement interrupts continuous stillness

      else {
        if (data.stillnessTiming) {
          result.stillnessInterrupted = true;
        }
        data.stillnessTiming = false;
      }
      break;
  }

  result.newState = data.state;
  return result;
}

// 15. HANDLE STATE MACHINE RESULTS
void handleDetectorResult(
  const DetectorResult &result,
  unsigned long now
) {
  // Print state changes only
  if (
    result.oldState != result.newState &&
    result.alertRequest == ALERT_NONE
  ) {
    switch (result.newState) {
      case STATE_MONITORING:
        if (result.freeFallTimedOut) {
          Serial.println(F("Free fall timed out. Monitoring resumed."));
        } else if (result.postImpactTimedOut) {
          Serial.print(F("Stillness was not confirmed within "));
          Serial.print(POST_IMPACT_TIMEOUT_MS / 1000UL);
          Serial.println(F(" seconds. Monitoring resumed."));
        } else {
          Serial.println(F("Returning to monitoring."));
        }
        break;

      case STATE_FREE_FALL_DETECTED:
        Serial.println(F("FREE FALL DETECTED."));
        Serial.println(F("Waiting for impact..."));
        break;

      case STATE_IMPACT_DETECTED:
        Serial.println(F("IMPACT DETECTED."));
        Serial.println(F("Checking for continuous stillness..."));
        break;
    }
  }

  // Report the beginning of a stillness period
  if (result.stillnessStarted) {
    Serial.print(F("Stillness detected. Starting "));
    Serial.print(STILLNESS_DELAY_MS / 1000UL);
    Serial.println(F("-second timer."));
  }

  // Report movement interrupting stillness
  if (result.stillnessInterrupted) {
    Serial.println(F("Movement detected. Stillness timer reset."));
  }
  // Process emergency alert requests
  if (result.alertRequest == ALERT_MANUAL_SOS) {
    triggerAlert(
      F("MANUAL SOS BUTTON PRESSED"),
      now
    );
  } else if (result.alertRequest == ALERT_FALL_CONFIRMED) {
    triggerAlert(
      F("FALL CONFIRMED: Free Fall + Impact + Stillness"),
      now
    );
  }
}

// 16. TRIGGER EMERGENCY ALERT
void triggerAlert(
  const __FlashStringHelper *reason,
  unsigned long now
) {

  // Use the loop's timestamp before printing the banner (to make sure first blink starts at the right time)
  alertStartTime = now;
  Serial.println(F(""));
  Serial.println(F("******************************"));
  Serial.println(F("     EMERGENCY ALERT!"));
  Serial.print(F("REASON: "));
  Serial.println(reason);
  Serial.println(F("******************************"));

  // Keep the alert active until manually cancelled
  alertActive = true;
  resetDetector(detector);
}

// 17. CLEAR EMERGENCY ALERT
void clearAlert() {
  alertActive = false;
  cancelHoldTiming = false;
  resetDetector(detector);

  // Explicitly switch off the LED and buzzer
  digitalWrite(LED_PIN, LOW);
  noTone(BUZZER_PIN);
  alertOutputOn = false;
  Serial.println(F(""));
  Serial.println(F("Emergency alert cancelled."));
  Serial.println(F("Returning to normal monitoring."));
}

// 18. LED AND BUZZER ALERT OUTPUTS
void updateAlertOutputs(unsigned long now) {

  // Start the blink cycle when the alert is triggered, rather than synchronising it with Arduino uptime
  bool shouldBeOn =
    alertActive &&
    ((now - alertStartTime) % ALERT_CYCLE_MS) <
    ALERT_ON_TIME_MS;

  // Only change hardware outputs when necessary

  if (shouldBeOn != alertOutputOn) {
    alertOutputOn = shouldBeOn;

    if (alertOutputOn) {
      digitalWrite(LED_PIN, HIGH);
      tone(BUZZER_PIN, BUZZER_FREQUENCY_HZ);
    } else {
      digitalWrite(LED_PIN, LOW);
      noTone(BUZZER_PIN);
    }
  }
}
