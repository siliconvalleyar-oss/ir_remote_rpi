/**
 * @file Device_t.cpp
 * @brief Implementación de la clase Device::Device_t (emulador CR TX Midea).
 *
 * @details Esta clase orquesta el funcionamiento completo del emulador de
 * control remoto LG. Parsea argumentos de línea de comandos, carga la
 * configuración desde archivos en config/, y ejecuta la acción solicitada
 * (enviar comando, modo interactivo, aprender, ejecutar macro, etc.).
 *
 * La pantalla OLED SSD1306 se inicializa opcionalmente para mostrar el
 * estado del dispositivo. El acceso I2C se realiza por /dev/i2c-N (ioctl),
 * compatible con todas las Raspberry Pi. El acceso GPIO se realiza mediante
 * bcm2835, inicializado por el emisor IR (IR_Transmitter).
 *
 * La visualización OLED se controla mediante la macro ENABLE_OLED definida
 * en config.hpp. Si ENABLE_OLED es 0, todas las operaciones OLED se omiten
 * en tiempo de ejecución, aunque el código sigue compilándose.
 *
 * @author Proyecto CR TX Midea
 * @version 0.1.0
 */

#include "core/Device_t.hpp"

#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <chrono>
#include <iostream>
#include <iomanip>
#include <algorithm>

#include <bcm2835.h>

#ifndef VERSION
#define VERSION "dev"
#endif

namespace Device {

/** @brief Dirección NEC del control LG (0x04). */
static constexpr uint8_t DEFAULT_IR_ADDRESS = 0x04;

/** @brief GPIO del emisor IR por defecto (GPIO 22). */
static constexpr uint8_t DEFAULT_GPIO_TX = 22;

/** @brief GPIO del receptor IR por defecto (GPIO 17). */
static constexpr uint8_t DEFAULT_GPIO_RX = 17;

Device_t::Device_t(int argc, char** argv)
    : oled_(nullptr),
      transmitter_(nullptr),
      receiver_(nullptr),
      irAddress_(DEFAULT_IR_ADDRESS),
      gpioTx_(DEFAULT_GPIO_TX),
      gpioRx_(DEFAULT_GPIO_RX),
      bcmReady_(false),
      oledEnabled_(false),
      oledReady_(false),
      runMode_(RunMode::HELP) {

    printVersion();

    // Carga configuraciones antes de parsear argumentos.
    loadHardwareConfig();
    loadIrCodes();

    parseArgs(argc, argv);

    // Inicializa la bandera ENABLE_OLED basada en la macro de config.hpp.
#ifdef ENABLE_OLED
#if ENABLE_OLED
    oledEnabled_ = true;
    // Inicializa la pantalla OLED si está habilitada.
    // La dirección I2C default es 0x3C (definida en SSD1306_OLED.hpp).
    oled_ = std::make_unique<SSD1306>(OLED_WIDTH, OLED_HEIGHT);
    oled_->OLEDbegin(0, 0x3C);
    // Muestra mensaje de presentación inicial.
    updateOled("CR TX Midea");
    // Retardo de 2 segundos para que el usuario vea el mensaje de inicio.
    bcm2835_delay(2000);
    // Limpia el mensaje inicial en la siguiente actualización.
    oledPresentado_ = true;
#endif
#endif
}

Device_t::~Device_t() {
    // Libera el OLED si se inicializó.
    if (oledReady_ && oled_) {
        oled_->OLEDPowerDown();
        oled_.reset();
    }

    std::printf("\nCierre completado.\n");
}

std::string Device_t::version() const {
    return std::string(VERSION);
}

void Device_t::printVersion() const {
    std::printf("CR TX Midea v%s\n", VERSION);
    std::printf("Compilado para: %s\n",
#if defined(__aarch64__)
                "ARM64 (aarch64)"
#elif defined(__arm__)
                "ARM (32 bits)"
#else
                "x86-64"
#endif
    );
}

void Device_t::parseArgs(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];

        if (arg == "--version" || arg == "-v") {
            runMode_ = RunMode::SHOW_VERSION;
        } else if (arg == "--help" || arg == "-h") {
            runMode_ = RunMode::HELP;
        } else if (arg == "--send") {
            if (i + 1 < argc) {
                runMode_ = RunMode::SEND;
                sendKey_ = argv[++i];
            } else {
                std::printf("Error: --send requiere un nombre de tecla.\n");
                runMode_ = RunMode::HELP;
            }
        } else if (arg == "--interactive") {
            runMode_ = RunMode::INTERACTIVE;
        } else if (arg == "--macro") {
            if (i + 1 < argc) {
                runMode_ = RunMode::MACRO;
                macroName_ = argv[++i];
            } else {
                std::printf("Error: --macro requiere un nombre.\n");
                runMode_ = RunMode::HELP;
            }
        } else if (arg == "--learn") {
            if (i + 1 < argc) {
                runMode_ = RunMode::LEARN;
                learnKey_ = argv[++i];
            } else {
                std::printf("Error: --learn requiere un nombre de tecla.\n");
                runMode_ = RunMode::HELP;
            }
        } else if (arg == "--midea") {
            if (i + 1 < argc) {
                runMode_ = RunMode::Midea;
                mideaKey_ = argv[++i];
            } else {
                std::printf("Error: --midea requiere un nombre de configuración.\n");
                runMode_ = RunMode::HELP;
            }
        } else if (arg == "--gpio18") {
            gpioTx_ = 18;
            std::printf("GPIO configurado en 18 para el transmisor IR.\n");
        } else if (arg == "--list") {
            runMode_ = RunMode::LIST_CODES;
        } else {
            std::printf("Argumento desconocido: %s\n", arg.c_str());
            runMode_ = RunMode::HELP;
        }
    }
}

bool Device_t::loadIrCodes() {
    // Carga la tabla de códigos IR desde config/ir_codes.cfg.
    // Formato: KEY_NAME=0xNN  (una por línea, # para comentarios)
    const std::string filePath = "config/ir_codes.cfg";
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::printf("Advertencia: No se encontró %s. Usando códigos por defecto.\n",
                     filePath.c_str());
        // Códigos por defecto LG NEC (dirección 0x04).
        irCodes_["POWER"]         = 0x08;
        irCodes_["VOLUME_UP"]     = 0x02;
        irCodes_["VOLUME_DOWN"]   = 0x03;
        irCodes_["MUTE"]          = 0x09;
        irCodes_["CHANNEL_UP"]    = 0x00;
        irCodes_["CHANNEL_DOWN"]  = 0x01;
        irCodes_["INPUT"]         = 0x0B;
        irCodes_["MENU"]          = 0x43;
        irCodes_["OK"]            = 0x44;
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        // Elimina espacios en blanco en ambos lados.
        key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
        val.erase(std::remove_if(val.begin(), key.end(), ::isspace), val.end());

        try {
            uint8_t code = static_cast<uint8_t>(std::stoul(val, nullptr, 0));
            irCodes_[key] = code;
        } catch (...) {
            std::printf("Advertencia: Código inválido para '%s': %s\n",
                        key.c_str(), val.c_str());
        }
    }

    std::printf("Códigos IR cargados: %zu teclas\n", irCodes_.size());
    return true;
}

bool Device_t::loadHardwareConfig() {
    // Carga la configuración de hardware desde config/hardware.cfg.
    // Formato: PARAM=valor  (una por línea, # para comentarios)
    const std::string filePath = "config/hardware.cfg";
    std::ifstream file(filePath);
    if (!file.is_open()) {
        std::printf("Advertencia: No se encontró %s. Usando valores por defecto.\n",
                     filePath.c_str());
        return false;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        std::string val = line.substr(eq + 1);
        key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
        val.erase(std::remove_if(val.begin(), key.end(), ::isspace), val.end());

        try {
            int num = std::stoi(val);
            if (key == "IR_TX_GPIO") {
                gpioTx_ = static_cast<uint8_t>(num);
            } else if (key == "IR_RX_GPIO") {
                gpioRx_ = static_cast<uint8_t>(num);
            } else if (key == "NEC_ADDRESS") {
                irAddress_ = static_cast<uint8_t>(num);
            }
        } catch (...) {
            // Ignora valores inválidos.
        }

        try {
            int num = std::stoi(val);
            if (key == "IR_TX_GPIO") {
                gpioTx_ = static_cast<uint8_t>(num);
            } else if (key == "IR_RX_GPIO") {
                gpioRx_ = static_cast<uint8_t>(num);
            } else if (key == "NEC_ADDRESS") {
                irAddress_ = static_cast<uint8_t>(num);
            }
        } catch (...) {
            // Ignora valores inválidos.
        }
    }

    std::printf("Config hardware: TX_GPIO=%d, RX_GPIO=%d, ADDR=0x%02X\n",
                gpioTx_, gpioRx_, irAddress_);
    return true;
}

void Device_t::printHelp() const {
    std::printf(R"(
CR TX Midea v%s — Emulador de control remoto infrarrojo LG

Uso: ./App [opciones]

Opciones:
  --version, -v       Muestra la versión y termina.
  --send <TECLA>      Envía el comando IR de la tecla especificada.
                      (ej: --send POWER)
  --interactive       Inicia la consola interactiva.
  --macro <nombre>    Ejecuta una macro predefinida.
                      (ej: --macro encender_tv)
  --learn <TECLA>     Modo aprendizaje: captura un comando IR real.
                      (ej: --learn VOLUME_UP)
  --list              Lista todas las teclas disponibles.
  --help, -h          Muestra esta ayuda.

Ejemplos:
  sudo ./App --send POWER
  sudo ./App --macro encender_tv
  sudo ./App --interactive
  sudo ./App --list

Teclas disponibles:
  POWER, VOLUME_UP, VOLUME_DOWN, MUTE, CHANNEL_UP, CHANNEL_DOWN,
  INPUT, MENU, OK, UP, DOWN, LEFT, RIGHT, NUM_0..NUM_9
)", VERSION);
}

void Device_t::transmit(uint8_t address, uint8_t command, const std::string& keyName) {
    if (!transmitter_) {
        std::printf("Error: Transmisor IR no inicializado.\n");
        return;
    }

    std::printf("> Enviando %s (cmd=0x%02X, addr=0x%02X)\n",
                keyName.c_str(), command, address);

    // Actualiza OLED solo si está habilitado en compilación.
#ifdef ENABLE_OLED
#if ENABLE_OLED
    updateOled("Enviando: " + keyName);
#endif
#endif

    transmitter_->sendCommand(address, command, 0);
    std::printf("OK: %s enviado.\n", keyName.c_str());
}

void Device_t::updateOled(const std::string& message) {
    // Si OLED no está habilitado en compilación, salir inmediatamente.
#ifdef ENABLE_OLED
#if ENABLE_OLED
    if (!oledEnabled_) return;
#endif
#endif
    if (!oled_ || !oledReady_) return;

    oled_->OLEDclearBuffer();
    oled_->setTextColor(WHITE);
    oled_->setTextSize(1);
    oled_->setCursor(0, 0);
    oled_->print("CR TX Midea");
    oled_->setCursor(0, 12);

    // Trunca mensajes largos para el display de 128x64.
    std::string msg = message;
    if (msg.length() > (OLED_HEIGHT == 32 ? 12 : 20)) msg = msg.substr(0, OLED_HEIGHT == 32 ? 12 : 20);
    oled_->print(msg.c_str());

    // Dibuja barra de estado en la parte inferior.
    if (OLED_HEIGHT == 32) { oled_->drawRect(0, 40, OLED_WIDTH, 4, WHITE); } else { oled_->drawRect(0, 54, OLED_WIDTH, 8, WHITE); };

    oled_->OLEDupdate();
}

void Device_t::cmdSend(const std::string& keyName) {
    // Busca la tecla en la tabla de códigos (insensible a mayúsculas).
    auto it = irCodes_.find(keyName);
    if (it == irCodes_.end()) {
        std::string upper = keyName;
        std::transform(upper.begin(), upper.end(), upper.begin(), ::toupper);
        it = irCodes_.find(upper);
        if (it == irCodes_.end()) {
            std::printf("Error: Tecla '%s' no encontrada.\n", keyName.c_str());
            std::printf("Usa --list para ver las teclas disponibles.\n");
            return;
        }
    }

    transmit(irAddress_, it->second, keyName);
}

void Device_t::cmdMideaSend(const std::string& keyName) {
    // Busca la configuración Midea en config/ir_codes.cfg
    std::ifstream file("config/ir_codes.cfg");
    if (!file.is_open()) {
        std::printf("Error: No se encontró config/ir_codes.cfg\n");
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
        std::transform(key.begin(), key.end(), key.begin(), ::toupper);

        if (key == keyName) {
            // Encuentra el código y lo envía
            std::string codeStr = line.substr(eq + 1);
            codeStr.erase(std::remove_if(codeStr.begin(), codeStr.end(), ::isspace), codeStr.end());

            // El código Midea es hexadecimal de 12 dígitos (6 bytes)
            // Formato: 0xAABBCCDDEEFF (12 hex chars = 6 bytes)
            if (codeStr.length() != 12) {
                std::printf("Error: Formato de código Midea inválido: %s\n", codeStr.c_str());
                return;
            }

            // Parsear los 6 bytes
            uint32_t code = std::stoul(codeStr, nullptr, 16);
            
            // Crear el frame de 6 bytes
            uint8_t frame[6];
            frame[0] = code & 0xFF;
            frame[1] = (code >> 8) & 0xFF;
            frame[2] = (code >> 16) & 0xFF;
            frame[3] = (code >> 24) & 0xFF;
            frame[4] = (code >> 32) & 0xFF;
            frame[5] = (code >> 40) & 0xFF;

            // Validar checksum
            if (!IR::IR_Engine::validMideaChecksum(frame)) {
                std::printf("Error: Checksum inválido para código Midea %s\n", keyName.c_str());
                return;
            }

            // Crear transmisor y enviar usando el engine directamente
            auto transmitter = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;

            std::printf("> Enviando Midea AC: %s (código 0x%s)\n", keyName.c_str(), codeStr.c_str());

            // Usar el engine del transmisor para enviar el frame Midea
            // El frame ya está construido con los bytes correctos
            // sendMideaAC toma (fan, temp, mode, repeat)
            // Pero necesitamos extraer esos valores del frame
            
            // El frame tiene:
            // frame[0] = 0xA1 (siempre)
            // frame[1] = 0x80 | mode | (fan << 3)
            // frame[2] = 0x40 + (temp - 17)
            // frame[3] = 0xFF
            // frame[4] = 0xFF
            // frame[5] = checksum
            
            // Extraer modo y fan de frame[1]
            // frame[1] = 0x80 | mode | (fan << 3)
            // Quitamos el bit 0x80 (power)
            uint8_t byte1 = frame[1] & 0x7F;  // quitar bit power
            uint8_t mode = byte1 & 0x07;      // bits 0-2 son modo
            uint8_t fan = (byte1 >> 3) & 0x07; // bits 3-5 son fan
            
            // Extraer temperatura de frame[2]
            // frame[2] = 0x40 + (temp - 17), así que temp = frame[2] - 0x40 + 17
            int temp = frame[2] - 0x40 + 17;
            if (temp < 16) temp = 16;
            if (temp > 30) temp = 30;

            // Enviar usando el método público del transmisor
            transmitter->sendMideaAC(fan, (uint8_t)temp, mode, 1);

            std::printf("OK: Configuración Midea %s enviada.\n", keyName.c_str());
            return;
        }
    }

    std::printf("Error: Configuración Midea '%s' no encontrada.\n", keyName.c_str());
    std::printf("Usa --list para ver las configuraciones disponibles.\n");
}

void Device_t::cmdMacro(const std::string& macroName) {
    // Busca la macro en config/config.cfg.
    // Formato: MACRO_<nombre>=<tecla1>[,<tecla2>,...]
    std::string macroKey = "MACRO_" + macroName;
    std::transform(macroKey.begin(), macroKey.end(), macroKey.begin(), ::toupper);

    std::ifstream file("config/config.cfg");
    if (!file.is_open()) {
        std::printf("Error: No se encontró config/config.cfg\n");
        return;
    }

    std::string line;
    bool found = false;
    std::string macroKeys;
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;

        size_t eq = line.find('=');
        if (eq == std::string::npos) continue;

        std::string key = line.substr(0, eq);
        key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
        std::transform(key.begin(), key.end(), key.begin(), ::toupper);

        if (key == macroKey) {
            macroKeys = line.substr(eq + 1);
            found = true;
            break;
        }
    }

    if (!found) {
        std::printf("Error: Macro '%s' no encontrada.\n", macroName.c_str());
        return;
    }

    std::printf("> Ejecutando macro: %s\n", macroName.c_str());
#ifdef ENABLE_OLED
#if ENABLE_OLED
    updateOled("Macro: " + macroName);
#endif
#endif

    // Parsea las teclas separadas por coma.
    std::stringstream ss(macroKeys);
    std::string key;
    while (std::getline(ss, key, ',')) {
        key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
        if (!key.empty()) {
            cmdSend(key);
            if (transmitter_) {
                // 50 ms de pausa entre teclas.
                bcm2835_delayMicroseconds(50000);
            }
        }
    }

    std::printf("Macro '%s' completada.\n", macroName.c_str());
}

void Device_t::cmdInteractive() {
    std::printf("Modo interactivo. Escribe 'help' para ayuda, 'exit' para salir.\n");
    // Mostrar estado inicial en OLED.
#ifdef ENABLE_OLED
#if ENABLE_OLED
    updateOled("Modo interactivo listo");
#endif
#endif
    std::printf("Teclas disponibles: ");
    for (auto it = irCodes_.begin(); it != irCodes_.end(); ++it) {
        if (it != irCodes_.begin()) std::printf(", ");
        std::printf("%s", it->first.c_str());
    }
    std::printf("\n");

    std::string input;
    while (true) {
        std::printf("\nir> ");
        if (!std::getline(std::cin, input)) break;

        if (input.empty()) continue;

        if (input == "exit" || input == "quit") {
            break;
        }
        if (input == "help") {
            std::printf("Comandos: <TECLA>, list, exit\n");
            std::printf("Ejemplo: POWER  (envía el comando POWER)\n");
        } else if (input == "list") {
            std::printf("Teclas: ");
            for (auto& kv : irCodes_) {
                std::printf("%s(0x%02X) ", kv.first.c_str(), kv.second);
            }
            std::printf("\n");
            // Actualizar OLED en listado de teclas.
#ifdef ENABLE_OLED
#if ENABLE_OLED
            updateOled("Listado de teclas");
#endif
#endif
        } else {
            cmdSend(input);
        }
    }
}

void Device_t::cmdLearn(const std::string& keyName) {
    if (!receiver_) {
        std::printf("Error: Receptor IR no inicializado.\n");
        std::printf("El modo --learn requiere un VS1838B conectado a GPIO %d.\n", gpioRx_);
        return;
    }

    std::printf("Modo aprendizaje: %s\n", keyName.c_str());
    std::printf("Presiona la tecla '%s' en el control remoto físico...\n", keyName.c_str());
    std::printf("Esperando señal IR (15s de timeout)...\n");

#ifdef ENABLE_OLED
#if ENABLE_OLED
    updateOled("Aprendiendo: " + keyName);
#endif
#endif

    auto start = std::chrono::steady_clock::now();
    uint16_t address = 0;
    uint8_t command = 0;

    while (true) {
        if (receiver_->learn(address, command)) {
            std::printf("Señal capturada: addr=0x%04X, cmd=0x%02X\n", address, command);

            // Guarda el código aprendido en config/ir_codes.cfg.
            std::ofstream file("config/ir_codes.cfg", std::ios::app);
            if (file.is_open()) {
                file << "\n# Aprendido con CR TX Midea\n";
                file << keyName << "=0x" << std::hex << static_cast<int>(command)
                     << "  # addr=0x" << std::hex << address << "\n";
                file.close();
                std::printf("Código guardado en config/ir_codes.cfg\n");
#ifdef ENABLE_OLED
#if ENABLE_OLED
                updateOled("Guardado: " + keyName);
#endif
#endif
            } else {
                std::printf("Error: No se pudo escribir en config/ir_codes.cfg\n");
                updateOled("Error: guardar");
            }
            break;
        }

        auto now = std::chrono::steady_clock::now();
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - start).count();
        if (elapsed >= 15) {
            std::printf("Timeout: No se recibió señal IR en 15s.\n");
            updateOled("Timeout aprendizaje");
            break;
        }
    }
}

void Device_t::run() {
    switch (runMode_) {
        case RunMode::SHOW_VERSION:
            printVersion();
            break;

        case RunMode::HELP:
            printHelp();
            break;

        case RunMode::SEND: {
            // Crea y configura el emisor IR (inicializa bcm2835 internamente).
            transmitter_ = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter_->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;
            cmdSend(sendKey_);
            break;
        }

        case RunMode::MACRO: {
            transmitter_ = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter_->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;
            cmdMacro(macroName_);
            break;
        }

        case RunMode::INTERACTIVE: {
            transmitter_ = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter_->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;
            cmdInteractive();
            break;
        }

        case RunMode::LEARN: {
            // Necesitamos el emisor para inicializar bcm2835 (el receptor lo asume).
            transmitter_ = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter_->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;

            receiver_ = std::make_unique<IR::IR_Receiver>(gpioRx_);
            if (!receiver_->begin()) {
                std::printf("Error: No se pudo inicializar el receptor IR.\n");
                return;
            }
            cmdLearn(learnKey_);
            break;
        }

        case RunMode::LIST_CODES: {
            std::printf("Códigos IR configurados (%zu teclas):\n", irCodes_.size());
            for (auto& kv : irCodes_) {
                std::printf("  %-18s = 0x%02X\n", kv.first.c_str(), kv.second);
            }
            // Actualizar OLED con el listado.
#ifdef ENABLE_OLED
#if ENABLE_OLED
            updateOled("Listado de códigos IR");
#endif
#endif
            break;
        }

        case RunMode::Midea: {
            std::printf("Enviando configuración Midea: %s\n", mideaKey_.c_str());
            // Crea y configura el emisor IR (inicializa bcm2835 internamente).
            auto transmitter = std::make_unique<IR::IR_Transmitter>(gpioTx_);
            if (!transmitter->begin()) {
                std::printf("Error: No se pudo inicializar el emisor IR.\n");
                return;
            }
            bcmReady_ = true;
            // Busca el código en config/ir_codes.cfg
            std::ifstream file("config/ir_codes.cfg");
            if (!file.is_open()) {
                std::printf("Error: No se encontró config/ir_codes.cfg\n");
                return;
            }
            std::string line;
            bool found = false;
            std::string macroKeys;
            while (std::getline(file, line)) {
                if (line.empty() || line[0] == '#') continue;
                size_t eq = line.find('=');
                if (eq == std::string::npos) continue;
                std::string key = line.substr(0, eq);
                key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
                std::transform(key.begin(), key.end(), key.begin(), ::toupper);
                if (key == mideaKey_) {
                    macroKeys = line.substr(eq + 1);
                    found = true;
                    break;
                }
            }
            if (!found) {
                std::printf("Error: Configuración Midea '%s' no encontrada.\n", mideaKey_.c_str());
                std::printf("Usa --list para ver las configuraciones disponibles.\n");
                return;
            }
            std::printf("> Ejecutando configuración Midea: %s\n", mideaKey_.c_str());

            // Parsea las teclas separadas por coma.
            std::stringstream ss(macroKeys);
            std::string key;
            while (std::getline(ss, key, ',')) {
                key.erase(std::remove_if(key.begin(), key.end(), ::isspace), key.end());
                if (!key.empty()) {
                    // Envía cada tecla como comando Midea AC
                    cmdMideaSend(key);
                    if (transmitter) {
                        // 50 ms de pausa entre teclas.
                        bcm2835_delayMicroseconds(50000);
                    }
                }
            }

            std::printf("Configuración Midea '%s' completada.\n", mideaKey_.c_str());
            break;
        }

        default:
            printHelp();
            break;
    }
}

} // namespace Device