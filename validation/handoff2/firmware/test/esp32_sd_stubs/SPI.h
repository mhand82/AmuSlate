#pragma once

class SPIClass {
public:
    bool started = false;
    unsigned defaultBegins = 0;

    SPIClass* bus() { return started ? this : nullptr; }
    void begin() {
        if (!started) {
            ++defaultBegins;
            started = true;
        }
    }
};
