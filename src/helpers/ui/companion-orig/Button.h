#pragma once

#include <Arduino.h>
#include <functional>

// Button timing configuration
#define BUTTON_DEBOUNCE_TIME_MS    50      // Debounce time in ms
#define BUTTON_CLICK_TIMEOUT_MS    500     // Max time between clicks for multi-click
#define BUTTON_LONG_PRESS_TIME_MS  3000    // Time to trigger long press (3 seconds)
#define BUTTON_READ_INTERVAL_MS    10      // How often to read the button

/// Button state machine with callbacks for press patterns.
class Button {
public:
    /// Press patterns reported by the button state machine.
    enum EventType {
        NONE,
        SHORT_PRESS,
        DOUBLE_PRESS,
        TRIPLE_PRESS,
        QUADRUPLE_PRESS,
        LONG_PRESS,
        ANY_PRESS
    };

    using EventCallback = std::function<void()>;

    /// Configure a digital button and its active level.
    Button(uint8_t pin, bool activeState = LOW);
    /// Configure an analog or digital button with its threshold and active level.
    Button(uint8_t pin, bool activeState, bool isAnalog, uint16_t analogThreshold = 20);
    
    /// Configure the button input and reset event timing.
    void begin();
    /// Sample the button and advance debounce and click state.
    void update();
    
    /// Register a callback for a short press.
    void onShortPress(EventCallback callback) { _onShortPress = callback; }
    /// Register a callback for a double press.
    void onDoublePress(EventCallback callback) { _onDoublePress = callback; }
    /// Register a callback for a triple press.
    void onTriplePress(EventCallback callback) { _onTriplePress = callback; }
    /// Register a callback for a quadruple press.
    void onQuadruplePress(EventCallback callback) { _onQuadruplePress = callback; }
    /// Register a callback for a long press.
    void onLongPress(EventCallback callback) { _onLongPress = callback; }
    /// Register a callback for every completed press.
    void onAnyPress(EventCallback callback) { _onAnyPress = callback; }
    
    /// Report whether the input is currently active.
    bool isPressed() const { return _currentState; }
    /// Return the most recently completed button event.
    EventType getLastEvent() const { return _lastEvent; }

private:
    /// Internal button state while counting and debouncing presses.
    enum State {
        IDLE,
        PRESSED,
        RELEASED,
        WAITING_FOR_MULTI_CLICK
    };

    uint8_t _pin;
    bool _activeState;
    bool _isAnalog;
    uint16_t _analogThreshold;
    
    State _state = IDLE;
    bool _currentState;
    bool _lastState;
    
    uint32_t _stateChangeTime = 0;
    uint32_t _pressTime = 0;
    uint32_t _releaseTime = 0;
    uint32_t _lastReadTime = 0;
    
    uint8_t _clickCount = 0;
    EventType _lastEvent = NONE;
    
    EventCallback _onShortPress = nullptr;
    EventCallback _onDoublePress = nullptr;
    EventCallback _onTriplePress = nullptr;
    EventCallback _onQuadruplePress = nullptr;
    EventCallback _onLongPress = nullptr;
    EventCallback _onAnyPress = nullptr;
    
    /// Sample the configured digital or analog button input.
    bool readButton();
    /// Update the button state machine after an input transition.
    void handleStateChange();
    /// Record the button event and invoke its callback.
    void triggerEvent(EventType event);
};