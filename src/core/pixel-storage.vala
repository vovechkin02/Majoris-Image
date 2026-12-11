namespace ImageKit {
    /** Packed sample translation shared by mutable storage, region validation and snapshots. */
    internal class PixelStorage {
        /** Maximum finite IEEE 754 binary16 magnitude. */
        private const float HALF_MAX = 65504.0f;

        /** Rejects unrepresentable samples instead of silently clipping or dropping alpha. */
        internal static bool accepts (PixelFormat format, PixelColor color) {
            if (!color.red.is_finite () || !color.green.is_finite () ||
                !color.blue.is_finite () || !color.alpha.is_finite () ||
                color.alpha < 0 || color.alpha > 1) {
                return false;
            }
            if (!format.has_alpha () && color.alpha != 1) {
                return false;
            }
            if (format == PixelFormat.RGBA16F) {
                return Math.fabs (color.red) <= HALF_MAX &&
                    Math.fabs (color.green) <= HALF_MAX && Math.fabs (color.blue) <= HALF_MAX;
            }
            return format == PixelFormat.RGBA32F ||
                (color.red >= 0 && color.red <= 1 && color.green >= 0 && color.green <= 1 &&
                color.blue >= 0 && color.blue <= 1);
        }

        /** Decodes a normalized sRGB channel to canonical linear light. */
        private static float decode_srgb (double value) {
            return (float) (value <= 0.04045 ? value / 12.92 :
                Math.pow ((value + 0.055) / 1.055, 2.4));
        }

        /** Builds the exact sRGB8 transfer table once for a bounded sampling operation. */
        internal static float[] srgb8_lookup () {
            var values = new float[256];
            for (var index = 0; index < values.length; index++) {
                values[index] = decode_srgb (index / 255.0);
            }
            return values;
        }

        /** Reads integer sRGB8 channels using the precomputed canonical transfer values. */
        internal static PixelColor read_srgb8 (uint8[] data, int offset, bool has_alpha,
                                                float[] values) {
            return PixelColor (values[data[offset]], values[data[offset + 1]],
                values[data[offset + 2]], has_alpha ? data[offset + 3] / 255.0f : 1.0f);
        }

        /** Encodes and rounds an already validated linear channel to integer sRGB. */
        private static uint16 encode_srgb (float value, int maximum) {
            double encoded = value <= 0.0031308 ? 12.92 * value :
                1.055 * Math.pow (value, 1.0 / 2.4) - 0.055;
            return (uint16) Math.round (encoded * maximum);
        }

        /** Reads a native-endian 16-bit value without alignment assumptions. */
        private static uint16 read_word (uint8[] data, int offset) {
            uint16 value = 0;
            Memory.copy (&value, &data[offset], 2);
            return value;
        }

        /** Writes a native-endian 16-bit value without alignment assumptions. */
        private static void write_word (uint8[] data, int offset, uint16 value) {
            Memory.copy (&data[offset], &value, 2);
        }

        /** Reads a native-endian binary32 value without alignment assumptions. */
        private static float read_float (uint8[] data, int offset) {
            float value = 0;
            Memory.copy (&value, &data[offset], 4);
            return value;
        }

        /** Writes a native-endian binary32 value without alignment assumptions. */
        private static void write_float (uint8[] data, int offset, float value) {
            Memory.copy (&data[offset], &value, 4);
        }

        /** Expands IEEE binary16, including subnormal and nonfinite values for validation. */
        private static float decode_half (uint16 word) {
            uint32 sign = ((uint32) word & 0x8000) << 16;
            uint32 exponent = ((uint32) word >> 10) & 31;
            uint32 mantissa = (uint32) word & 1023;
            if (exponent == 0 && mantissa != 0) {
                float value = (float) (mantissa / 16777216.0);
                return sign != 0 ? -value : value;
            }
            uint32 bits = sign;
            if (exponent == 31) {
                bits |= 0x7f800000 | (mantissa << 13);
            } else if (exponent != 0) {
                bits |= ((exponent + 112) << 23) | (mantissa << 13);
            }
            float result = 0;
            Memory.copy (&result, &bits, 4);
            return result;
        }

        /** Rounds finite, representable binary32 to binary16 using ties-to-even. */
        private static uint16 encode_half (float value) {
            uint32 bits = 0;
            Memory.copy (&bits, &value, 4);
            uint32 sign = (bits >> 16) & 0x8000;
            uint32 exponent = (bits >> 23) & 255;
            uint32 mantissa = bits & 0x7fffff;
            if (exponent < 102) {
                return (uint16) sign;
            }
            if (exponent < 113) {
                int shift = 126 - (int) exponent;
                mantissa |= 0x800000;
                uint32 rounded = (mantissa + (((uint32) 1 << (shift - 1)) - 1) +
                    ((mantissa >> shift) & 1)) >> shift;
                return (uint16) (sign | rounded);
            }
            uint32 rounded = (mantissa + 0xfff + ((mantissa >> 13) & 1)) >> 13;
            return (uint16) (sign | (((exponent - 112) << 10) + rounded));
        }

        /** Reads one packed pixel as a canonical straight-alpha sample. */
        internal static PixelColor read (PixelFormat format, uint8[] data, int offset) {
            switch (format) {
                case PixelFormat.RGB8:
                case PixelFormat.RGBA8:
                    return PixelColor (decode_srgb (data[offset] / 255.0),
                        decode_srgb (data[offset + 1] / 255.0),
                        decode_srgb (data[offset + 2] / 255.0),
                        format.has_alpha () ? data[offset + 3] / 255.0f : 1.0f);
                case PixelFormat.RGB16:
                case PixelFormat.RGBA16:
                    return PixelColor (decode_srgb (read_word (data, offset) / 65535.0),
                        decode_srgb (read_word (data, offset + 2) / 65535.0),
                        decode_srgb (read_word (data, offset + 4) / 65535.0),
                        format.has_alpha () ? read_word (data, offset + 6) / 65535.0f : 1.0f);
                case PixelFormat.RGBA16F:
                    return PixelColor (decode_half (read_word (data, offset)),
                        decode_half (read_word (data, offset + 2)),
                        decode_half (read_word (data, offset + 4)),
                        decode_half (read_word (data, offset + 6)));
                default:
                    return PixelColor (read_float (data, offset), read_float (data, offset + 4),
                        read_float (data, offset + 8), read_float (data, offset + 12));
            }
        }

        /** Stores a validated canonical sample in the selected packed representation. */
        internal static void write (PixelFormat format, uint8[] data, int offset, PixelColor color) {
            switch (format) {
                case PixelFormat.RGB8:
                case PixelFormat.RGBA8:
                    data[offset] = (uint8) encode_srgb (color.red, 255);
                    data[offset + 1] = (uint8) encode_srgb (color.green, 255);
                    data[offset + 2] = (uint8) encode_srgb (color.blue, 255);
                    if (format.has_alpha ()) {
                        data[offset + 3] = (uint8) Math.round (color.alpha * 255.0);
                    }
                    break;
                case PixelFormat.RGB16:
                case PixelFormat.RGBA16:
                    write_word (data, offset, encode_srgb (color.red, 65535));
                    write_word (data, offset + 2, encode_srgb (color.green, 65535));
                    write_word (data, offset + 4, encode_srgb (color.blue, 65535));
                    if (format.has_alpha ()) {
                        write_word (data, offset + 6, (uint16) Math.round (color.alpha * 65535.0));
                    }
                    break;
                case PixelFormat.RGBA16F:
                    write_word (data, offset, encode_half (color.red));
                    write_word (data, offset + 2, encode_half (color.green));
                    write_word (data, offset + 4, encode_half (color.blue));
                    write_word (data, offset + 6, encode_half (color.alpha));
                    break;
                default:
                    write_float (data, offset, color.red);
                    write_float (data, offset + 4, color.green);
                    write_float (data, offset + 8, color.blue);
                    write_float (data, offset + 12, color.alpha);
                    break;
            }
        }
    }
}
