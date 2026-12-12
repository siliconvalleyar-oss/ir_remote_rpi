/**
 * @file IR_Engine.cpp
 * @brief Implementación del motor de codificación NEC/Midea.
 *
 * @details Genera la portadora de 38 kHz y las tramas NEC/Midea mediante
 * bcm2835_gpio_write() y bcm2835_delayMicroseconds(). Cada ciclo de la
 * portadora dura ~26.3 µs (13 µs alto + 13 µs bajo), lo que da una
 * frecuencia de ~38 kHz dentro de la tolerancia del receptor (±20%).
 */

#include "engine/IR_Engine.hpp"

#include <bcm2835.h>

namespace IR {

// --- Función auxiliar: reverse bits de 8 bits ---
// Colocada fuera de la clase para usarla en calcMideaChecksum
uint8_t rev8(uint8_t x) {
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {
        r = (r << 1) | (x & 1);
        x >>= 1;
    }
    return r;
}

// --- Constantes de temporización NEC (microsegundos) ---
// Start frame: 9000 µs burst + 4500 µs space
// Repeat frame: 9000 µs burst + 2250 µs space
// Bit 0: 562.5 µs burst + 562.5 µs space
// Bit 1: 562.5 µs burst + 1687.5 µs space
// Stop: 562.5 µs burst
// Carrier: 38 kHz -> 13 µs high, 13 µs low (26 µs period ≈ 38.46 kHz)

// --- Constantes de temporización Midea AC (microsegundos) ---
// Burst de inicio: 4450 µs
// Bit 0: 560 µs burst + 560 µs space
// Bit 1: 560 µs burst + 1680 µs space
// Frame gap: 4500 µs

IR_Engine::IR_Engine(uint8_t gpioPin)
    : pin_(gpioPin) {
}

uint8_t IR_Engine::invertByte(uint8_t data) {
    return static_cast<uint8_t>(~data);
}

// Calcula checksum para Midea AC de 5 bytes.
// Fórmula: s = sum(rev8(x) for x in b5) & 0xFF, entonces checksum = rev8((256 - s) & 0xFF)
uint8_t IR_Engine::calcMideaChecksum(uint8_t b5[5]) {
    int sum = 0;
    for (int i = 0; i < 5; i++) {
        sum += rev8(b5[i]);
    }
    uint8_t s = sum & 0xFF;
    return rev8((256 - s) & 0xFF);
}

bool IR_Engine::validMideaChecksum(uint8_t frame[6]) {
    // Calculamos checksum sobre los primeros 5 bytes
    uint8_t cs = calcMideaChecksum(frame);
    // El checksum almacenado es el sexto byte
    return (frame[5] == cs);
}

void IR_Engine::carrierBurst(uint16_t durationUs) {
    // Genera portadora 38 kHz toggleando el pin GPIO.
    // Cada ciclo = 13 µs alto + 13 µs bajo ≈ 26 µs (≈ 38.46 kHz).
    uint32_t cycles = durationUs / 26;  // número de ciclos completos
    for (uint32_t i = 0; i < cycles; ++i) {
        bcm2835_gpio_write(pin_, HIGH);
        bcm2835_delayMicroseconds(13);
        bcm2835_gpio_write(pin_, LOW);
        bcm2835_delayMicroseconds(13);
    }
}

void IR_Engine::spaceBurst(uint16_t durationUs) {
    // Asegura el pin en bajo durante el espacio.
    bcm2835_gpio_write(pin_, LOW);
    bcm2835_delayMicroseconds(durationUs);
}

void IR_Engine::sendStartFrame() {
    // Inicio NEC: 9 ms de portadora + 4.5 ms de espacio
    carrierBurst(9000);
    spaceBurst(4500);
}

void IR_Engine::sendStartFrameMidea() {
    // Inicio Midea AC: 4450 µs de portadora + 4450 µs de espacio
    carrierBurst(4450);
    spaceBurst(4450);
}

void IR_Engine::sendByte(uint8_t data, bool isMidea) {
    // Transmite 8 bits, LSB primero.
    // Modo NEC: Bit 0: 560 µs burst + 560 µs space
    //          Bit 1: 560 µs burst + 1690 µs space
    // Modo Midea: Bit 0: 560 µs burst + 560 µs space
    //             Bit 1: 560 µs burst + 1680 µs space
    for (int i = 0; i < 8; ++i) {
        if (data & 0x01) {
            // Bit 1
            carrierBurst(560);
            if (isMidea) {
                spaceBurst(1680);
            } else {
                spaceBurst(1690);
            }
        } else {
            // Bit 0
            carrierBurst(560);
            spaceBurst(560);
        }
        data >>= 1;
    }
}

void IR_Engine::sendStopBit() {
    // Parada NEC: 560 µs de portadora
    carrierBurst(560);
}

// Envía frame de repetición NEC (9 ms burst + 2.25 ms space)
void IR_Engine::sendRepeatFrame() {
    // Repetición NEC: 9 ms de portadora + 2.25 ms de espacio
    // (usado para teclas mantenidas)
    carrierBurst(9000);
    spaceBurst(2250);
}

// Envía una trama NEC completa.
// @param address Dirección de 8 bits (ej. 0x04 para LG).
// @param command Código de comando (8 bits).
// @param repeat Número de repeticiones tras la trama inicial.
void IR_Engine::sendNEC(uint8_t address, uint8_t command, uint8_t repeat) {
    // Trama NEC completa:
    // 1. Start frame (9 ms burst + 4.5 ms space)
    // 2. 32 bits: addr(8) | ~addr(8) | cmd(8) | ~cmd(8)  [LSB first]
    // 3. Stop bit (560 µs burst)
    sendStartFrame();
    sendByte(address, false);            // dirección
    sendByte(invertByte(address), false); // complemento de dirección
    sendByte(command, false);             // comando
    sendByte(invertByte(command), false); // complemento de comando
    sendStopBit();

    // Envía repeticiones si se solicita (gap de 45 ms + repeat frame)
    for (uint8_t r = 0; r < repeat; ++r) {
        // Gap entre tramas: al menos 45 ms sin portadora
        spaceBurst(45000);
        sendRepeatFrame();
    }
}

// Envía un comando Midea AC de 6 bytes (48 bits).
// Formato: 0x A1 B1 B2 B3 B4 checksum
// donde:
// B1 = 0x80 | mode | (fan << 3)
//    Para build(True, 0, 1, 17) -> B1 = 0x88: 0x80 | 0 | (1<<3) = 0x88. Correcto.
// B2 = 0x40 + (temp - 17)  [Celsius, rango 16-30]
//    Para temp=17: 0x40. Para temp=30: 0x4D. Confirmado por tests.
// B3 = 0xFF (siempre)
// B4 = 0xFF (siempre)
// B5 = checksum calculado sobre B0-B4
void IR_Engine::sendMideaAC(uint8_t fan, uint8_t temp, uint8_t mode, uint8_t repeat) {
    // Construir los 6 bytes del frame
    uint8_t frame[6];

    // Byte 0: siempre 0xA1 (tipo de mensaje - comando)
    frame[0] = 0xA1;

    // Byte 1: 0x80 | mode | (fan << 3)
    // mode: 0=cool, 1=dry, 2=auto, 3=heat
    // fan: 0=auto, 1=low, 2=med, 3=high
    frame[1] = 0x80 | mode | (fan << 3);

    // Byte 2: 0x40 + (temp - 17) para Celsius
    // Validamos rango 16-30
    int tempValid = temp;
    if (tempValid < 16) tempValid = 16;
    if (tempValid > 30) tempValid = 30;
    frame[2] = 0x40 + (tempValid - 17);

    // Byte 3: 0xFF (siempre)
    frame[3] = 0xFF;

    // Byte 4: 0xFF (siempre)
    frame[4] = 0xFF;

    // Byte 5: checksum sobre los primeros 5 bytes
    frame[5] = calcMideaChecksum(frame);

    // Ahora transmitir el frame por IR
    // Formato Midea AC:
    // - Header: 4450 µs mark + 4450 µs space
    // - 6 bytes transmitidos LSB first (cada byte 8 bits LSB first)
    // - Final: 105600 µs space (gap entre frames repetidos)
    // - El frame se repite 'repeat' veces

    sendStartFrameMidea();

    // Transmitir los 6 bytes (48 bits) LSB first
    // Cada byte se envía con bits LSB first: bit 0 primero
    for (int byteIdx = 0; byteIdx < 6; byteIdx++) {
        uint8_t byte = frame[byteIdx];
        for (int bit = 0; bit < 8; bit++) {
            bool bitValue = (byte >> bit) & 1;
            carrierBurst(560);
            if (bitValue) {
                spaceBurst(1680);  // Bit 1
            } else {
                spaceBurst(560);   // Bit 0
            }
        }
    }

    // Gap entre frames: 4500 µs (estándar)
    spaceBurst(4500);

    // Enviar repeticiones
    for (uint8_t r = 0; r < repeat; ++r) {
        // El protocolo Midea envía el frame dos veces seguidas
        // con 105600 µs de gap, o sends con gap menor
        // Para compatibilidad, enviamos gap de 4500 µs
        // y el receiver handle la repetición
        // Para un repeat de 1, enviamos el frame completo otra vez
        if (repeat > 0) {
            // Re-transmitir el frame
            sendStartFrameMidea();
            for (int byteIdx = 0; byteIdx < 6; byteIdx++) {
                uint8_t byte = frame[byteIdx];
                for (int bit = 0; bit < 8; bit++) {
                    bool bitValue = (byte >> bit) & 1;
                    carrierBurst(560);
                    if (bitValue) {
                        spaceBurst(1680);
                    } else {
                        spaceBurst(560);
                    }
                }
            }
            spaceBurst(4500);
        }
    }
}

} // namespace IR