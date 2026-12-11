# Configuración GPIO del LED IR (SIN transistor)

Documentación de cómo funciona el LED IR cuando se conecta directamente al GPIO
de la Raspberry Pi sin usar transistor de potencia.

## Configuración actual (SIN transistor)

```
+3.3V ──── Anodo (+) LED IR ──── Cátodo (-) LED IR ──── 470Ω ── GPIO4
```

### ¿Cómo funciona?

| Estado GPIO4 | LED IR | Corriente |
|-------------|--------|-----------|
| **LOW (0V)** | **ENCENDIDO** | ~4.3 mA (límite GPIO) |
| **HIGH (3.3V)** | **APAGADO** | Sin corriente |

### Archivo de configuración

El comportamiento está definido en:

**`src/drivers/IR_Transmitter.cpp`** (línea 45):

```cpp
// Inicializa con el LED apagado (nivel bajo).
bcm2835_gpio_write(gpioPin_, LOW);
```

Y durante la transmisión NEC, el GPIO togglea entre LOW y HIGH a 38 kHz para
generar la señal de modulación.

### Conexión física

```
+3.3V ──── Anodo (+) LED IR
           │
           Cátodo (-) LED IR
                   │
                   470Ω
                     │
                   GPIO4
                     │
                   GND interno RPi
```

### Limitaciones

- **Alcance**: 2-3 metros máximo (misma habitación)
- **Corriente**: ~4.3 mA (máximo 16 mA del GPIO)
- **Sin transistor**: Sin amplificación de potencia
- **Señal**: 38 kHz modulación NEC integrada en el código

### Advertencias

⚠️ **No exceder 3.3V** en GPIO4. El Raspberry Pi GPIO no tolera 5V.
⚠️ **Resistencia 470Ω** recomendada para limitar corriente a ~4.3 mA.
⚠️ **Sin transistor**: El alcance será limitado comparado con configuración
  con transistor NPN (5-8 metros aproximados).
⚠️ **No conectar +5V** al LED o GPIO4 (daño asegurado).

### ¿Para qué sirve?

Esta configuración es útil para:
- Pruebas y desarrollo rápido
- Alcance corto (misma habitación)
- Proyectos donde no se quiere añadir componentes externos
- Aprendizaje de la tecnología IR

### Si necesita MAYOR alcance

Añada un transistor NPN (2N2222, BC547, S8050...) con la configuración:

```
GPIO4 ── R_base 1kΩ ── Base NPN
           │
Colector ── LED IR ── Cátodo
           │
Emitente ── GND
```

Con transistor, el código funciona Igual (GPIO4 = LOW enciende LED),
pero el transistor amplifica la corriente permitiendo mayor alcance.

### Configuración actual de códigos IR

El proyecto usa códigos IR NEC de 8 bits predefinidos en `config/ir_codes.cfg`:

```
POWER=0x00
MODE=0x01
FAN=0x02
SWING=0x02
```

**Estos códigos son genéricos para Midea** y pueden que no correspondan exactamente
a tu modelo de aire acondicionado específico. Si tienes el control remoto original,
puedes capturar señales usando el modo aprendizaje o herramienta LIRC.

### Si tienes códigos RAW de LIRC

Si capturaste señales usando LIRC y tienes el formato RAW (como el que mostraste):

```
4442 4435 530 1663 530 552 530 1664 ... (más números)
```

Estos códigos RAW contienen la señal IR completa con marcas de tiempo precisas.
Puedes:

1. **Usar herramientas LIRC**: `ir-ctl`, `mode2`, `ir-keytable` para enviar la señal.
2. **Extraer bytes NEC**: Los primeros bytes a menudo siguen el protocolo Coolix de Midea:
   - Byte 0: siempre `0xB2`
   - Byte 1: `(fan << 5) | 0x1F`
   - Byte 2: `(tempCode << 4) | (mode << 2)`
   
   Donde `tempCode` y `mode` dependen de la temperatura y modo del AC.

3. **Convertir a formato NEC**: Si logras extraer los 3 bytes de datos, puedes
   agregar nuevos códigos a `config/ir_codes.cfg` con formato `NOMBRE=0xNN`.

### Relación con `config/hardware.cfg`

Actualmente tiene:

```
IR_TX_GPIO=4
```

Para volver a GPIO 22 (configuración original):

```
IR_TX_GPIO=22
```

Y reconectar el LED al pin físico 15 del conector de 40 pines.
