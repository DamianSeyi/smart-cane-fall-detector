# Smart walking cane: fall detection

An Arduino fall detector for a smart walking cane, simulated in Tinkercad. It raises an alert when it sees the pattern of a fall: free fall, then an impact, then 2 seconds of stillness. The user can also raise an alert at any time with an SOS button.

[Run the simulation in Tinkercad](https://www.tinkercad.com/things/edJCCeKgCVM-smart-walking-cane-fall-detection?sharecode=6s3NJjub7iz7MpwBEWsadWqTkuun06mLE8PlMPZFstM)

![The circuit in Tinkercad](circuit.png)

## How it works

Every 20ms the cane reads its accelerometer and works out the total acceleration (the magnitude of the X, Y and Z readings). Using the magnitude means it works whichever way the cane is pointing. At rest the magnitude is 1g, from gravity.

A fall happens as a sequence, so the code is a state machine:

```mermaid
stateDiagram-v2
    state "Monitoring" as Monitoring
    state "Free fall detected" as FreeFall
    state "Impact detected" as Impact
    state "Alert: LED and buzzer" as Alert

    [*] --> Monitoring
    Monitoring --> FreeFall: below 0.5g
    FreeFall --> Monitoring: no impact within 5s
    FreeFall --> Impact: above 2g
    Impact --> Impact: movement restarts the 2s timer
    Impact --> Monitoring: no stillness within 10s
    Impact --> Alert: 0.8 to 1.2g for 2s
    Alert --> Monitoring: new SOS press held for 3s
    note left of Alert: An SOS press in any state raises the alert straight away
```

| Stage | Condition | Time limit |
| --- | --- | --- |
| Free fall | Magnitude below 0.5g | An impact must follow within 5s |
| Impact | Magnitude above 2.0g | Stillness must start within 10s |
| Stillness | Magnitude from 0.8 to 1.2g | Must last 2s without a break |

- Any movement during the 2s check restarts the timer.
- The alert flashes the LED and sounds the buzzer, on for half of every second, until it's cancelled.
- To cancel, press SOS again and hold it for 3s. The press that raised an alert can't cancel it.

## Hardware

Built in Tinkercad Circuits on an Arduino Uno. Three potentiometers stand in for the accelerometer's X, Y and Z axes: a reading of 512 is 0g, and every 100 above or below it is 1g.

| Part | Arduino pin |
| --- | --- |
| X, Y and Z potentiometers (wipers) | A0, A1, A2 |
| SOS push button, to GND (uses the internal pull-up) | 2 |
| LED | 7 |
| Piezo buzzer | 8 |

## Running it

1. Open the Tinkercad link, click **Start Simulation** and open the **Serial Monitor**.
2. Set the knobs to rest: X = 512, Y = 512, Z = 612, which is 1g on Z. If every knob is in the middle, the cane reads 0g, which counts as free fall.
3. Follow the test sequence printed at start-up:
   1. Free fall: turn Z to 512.
   2. Impact, within 5s: turn Z back to 612, then X to 1023.
   3. Lying still on its side: turn X to 612 and Z to 512.
4. The alert starts 2s after the stillness begins.

Close values are fine, because each range has some margin. To see live readings while you set the knobs, set `DEBUG_SENSOR_READINGS` to `true`.

## Tests

I ran every test in the Tinkercad simulation on 25 December 2026, and all 9 passed.

| # | Test | Steps | Expected | Result |
| --- | --- | --- | --- | --- |
| 1 | Resting | Leave the knobs at rest for 30s | No messages and no alert | Pass |
| 2 | Full fall | Follow the test sequence | Free fall, impact and stillness messages, then a fall alert 2s later | Pass |
| 3 | Knock without a fall | From rest, turn X to 1023 and back | No alert | Pass |
| 4 | Free fall with no impact | Turn Z to 512 for 3s, then back to 612 | "Free fall timed out" 5s after the free fall | Pass |
| 5 | Keeps moving after an impact | After the impact, leave X at 1023 | "Stillness was not confirmed within 10 seconds" | Pass |
| 6 | Movement during the stillness check | During the 2s timer, turn X up and back, within 10s of the impact | "Stillness timer reset", then a fall alert 2s after the stillness starts again | Pass |
| 7 | SOS | Press SOS | Immediate alert: "MANUAL SOS BUTTON PRESSED" | Pass |
| 8 | Short press during an alert | Press SOS again for less than 3s | "Cancellation interrupted", and the alert carries on | Pass |
| 9 | Cancel | Press SOS again and hold it for 3s | "Emergency alert cancelled", and the LED and buzzer turn off | Pass |

## Design decisions

- **A state machine, not logic gates.** The first version was designed as a logic circuit: A = S + F·I·T, meaning alert if SOS is pressed, or if free fall, impact and stillness are all true. Logic gates only see the present moment, but in a real fall those three happen one after another. The state machine remembers what has happened and when.
- **Detection kept separate from the hardware.** `updateFallDetector()` takes the magnitude, the SOS state and the time, and returns the new state and any alert. It never reads a pin, so it can be tested on a PC. The same logic, in portable C with unit tests, is in [fall-detector-c](https://github.com/DamianSeyi/fall-detector-c).
- **No `delay()`.** Everything is timed with `millis()`, so the SOS button is checked on every pass of the loop. Timers use unsigned subtraction (`now - start`), which stays correct when `millis()` rolls over after about 49 days.
- **A debounced button.** A press only counts once the reading has been steady for 30ms.
- **Fixed text kept in flash memory.** Messages use `F("...")`, which saves the Uno's 2 KB of RAM.

## Limitations

- The accelerometer is simulated, so the thresholds haven't been tested on real falls.
- The 5s window between free fall and impact is long so the knobs can be turned by hand. Real hardware should start at about 500ms, and should require free fall to last about 100ms before it counts.
- A dropped cane looks like a fall: free fall, an impact, then lying still. Picking it up resets the check, and the cancel button covers the rest.
- If someone keeps moving for more than 10s after an impact, the check gives up.
- The alert only works locally, through the LED and buzzer. A real cane would need to contact someone.

## Next steps

- Use a real accelerometer, such as an ADXL345 or MPU-6050, at 50 to 100 readings a second.
- Add the 100ms minimum free-fall time, and set the thresholds from recorded movement data.
- Send the alert to a phone over Bluetooth.

## Background

This started as my Year 1 Computer Systems project at Birmingham City University. This version is a rewrite that adds the free-fall stage, non-blocking timing, a cancel option and a test plan.
