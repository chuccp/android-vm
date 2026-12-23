#include "nativevm/a64_crypto.h"

#include <algorithm>
#include <array>
#include <cstring>

namespace nestvm::nativevm {
namespace {

uint8_t RotateLeft8(uint8_t value, unsigned amount) {
  return static_cast<uint8_t>((value << amount) | (value >> (8 - amount)));
}

uint8_t GfMultiply(uint8_t left, uint8_t right) {
  uint8_t result = 0;
  for (unsigned bit = 0; bit < 8; ++bit) {
    if ((right & (1u << bit)) != 0) result ^= left;
    const bool high_bit = (left & 0x80u) != 0;
    left = static_cast<uint8_t>(left << 1);
    if (high_bit) left ^= 0x1Bu;
  }
  return result;
}

uint8_t GfInverse(uint8_t value) {
  if (value == 0) return 0;
  uint8_t result = 1;
  uint8_t power = value;
  unsigned exponent = 254;
  while (exponent != 0) {
    if ((exponent & 1u) != 0) result = GfMultiply(result, power);
    power = GfMultiply(power, power);
    exponent >>= 1;
  }
  return result;
}

const std::array<uint8_t, 256>& SBox() {
  static const std::array<uint8_t, 256> table = [] {
    std::array<uint8_t, 256> values = {};
    for (size_t index = 0; index < values.size(); ++index) {
      const uint8_t inverse = GfInverse(static_cast<uint8_t>(index));
      values[index] = static_cast<uint8_t>(
          inverse ^ RotateLeft8(inverse, 1) ^ RotateLeft8(inverse, 2) ^
          RotateLeft8(inverse, 3) ^ RotateLeft8(inverse, 4) ^ 0x63u);
    }
    return values;
  }();
  return table;
}

const std::array<uint8_t, 256>& InverseSBox() {
  static const std::array<uint8_t, 256> table = [] {
    std::array<uint8_t, 256> values = {};
    const auto& forward = SBox();
    for (size_t index = 0; index < values.size(); ++index) {
      values[forward[index]] = static_cast<uint8_t>(index);
    }
    return values;
  }();
  return table;
}

void ShiftRows(uint8_t* output, const uint8_t* input) {
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      output[row + column * 4] =
          input[row + ((column + row) & 3u) * 4];
    }
  }
}

void InverseShiftRows(uint8_t* output, const uint8_t* input) {
  for (size_t row = 0; row < 4; ++row) {
    for (size_t column = 0; column < 4; ++column) {
      output[row + column * 4] =
          input[row + ((column + 4 - row) & 3u) * 4];
    }
  }
}

void SubstituteBytes(uint8_t* output, const uint8_t* input) {
  const auto& table = SBox();
  for (size_t index = 0; index < 16; ++index) {
    output[index] = table[input[index]];
  }
}

void InverseSubstituteBytes(uint8_t* output, const uint8_t* input) {
  const auto& table = InverseSBox();
  for (size_t index = 0; index < 16; ++index) {
    output[index] = table[input[index]];
  }
}

void MixColumns(uint8_t* output, const uint8_t* input, bool inverse) {
  static constexpr uint8_t kForward[4] = {2, 3, 1, 1};
  static constexpr uint8_t kInverse[4] = {14, 11, 13, 9};
  const uint8_t* matrix = inverse ? kInverse : kForward;
  for (size_t column = 0; column < 4; ++column) {
    const uint8_t* source = input + column * 4;
    uint8_t* destination = output + column * 4;
    for (size_t row = 0; row < 4; ++row) {
      uint8_t value = 0;
      for (size_t index = 0; index < 4; ++index) {
        value ^= GfMultiply(source[index], matrix[(index + 4 - row) & 3u]);
      }
      destination[row] = value;
    }
  }
}

void ExecuteAesRound(A64ThreadContext& context, uint32_t instruction,
                     uint8_t opcode) {
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  uint8_t state[16] = {};
  uint8_t intermediate[16] = {};
  uint8_t output[16] = {};
  std::memcpy(state, context.vector[destination], sizeof(state));
  if (opcode == 0x4u || opcode == 0x5u) {
    for (size_t index = 0; index < sizeof(state); ++index) {
      state[index] ^= context.vector[left][index];
    }
  } else {
    std::memcpy(state, context.vector[left], sizeof(state));
  }
  if (opcode == 0x4u) {
    SubstituteBytes(intermediate, state);
    ShiftRows(output, intermediate);
  } else if (opcode == 0x5u) {
    InverseShiftRows(intermediate, state);
    InverseSubstituteBytes(output, intermediate);
  } else if (opcode == 0x6u) {
    MixColumns(output, state, false);
  } else {
    MixColumns(output, state, true);
  }
  std::memcpy(context.vector[destination], output, sizeof(output));
}

uint32_t RotateRight32(uint32_t value, unsigned amount) {
  return (value >> amount) | (value << (32 - amount));
}

uint32_t RotateLeft32(uint32_t value, unsigned amount) {
  return (value << amount) | (value >> (32 - amount));
}

uint64_t RotateRight64(uint64_t value, unsigned amount) {
  return (value >> amount) | (value << (64 - amount));
}

uint32_t Choose(uint32_t x, uint32_t y, uint32_t z) {
  return (x & (y ^ z)) ^ z;
}

uint32_t Majority(uint32_t x, uint32_t y, uint32_t z) {
  return (x & y) | ((x | y) & z);
}

uint32_t Sha256BigSigma0(uint32_t value) {
  return RotateRight32(value, 2) ^ RotateRight32(value, 13) ^
         RotateRight32(value, 22);
}

uint32_t Sha256BigSigma1(uint32_t value) {
  return RotateRight32(value, 6) ^ RotateRight32(value, 11) ^
         RotateRight32(value, 25);
}

uint32_t Sha256SmallSigma0(uint32_t value) {
  return RotateRight32(value, 7) ^ RotateRight32(value, 18) ^ (value >> 3);
}

uint32_t Sha256SmallSigma1(uint32_t value) {
  return RotateRight32(value, 17) ^ RotateRight32(value, 19) ^ (value >> 10);
}

void ReadWords(const uint8_t* bytes, uint32_t* words) {
  std::memcpy(words, bytes, 16);
}

void WriteWords(uint8_t* bytes, const uint32_t* words) {
  std::memcpy(bytes, words, 16);
}

bool ExecuteSha1(uint32_t instruction, A64ThreadContext& context) {
  const uint32_t operation = instruction & 0xFF20FC00u;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  if (operation == 0x5E000000u || operation == 0x5E001000u ||
      operation == 0x5E002000u) {
    uint32_t d[4] = {};
    uint32_t n[4] = {};
    uint32_t m[4] = {};
    ReadWords(context.vector[destination], d);
    ReadWords(context.vector[left], n);
    ReadWords(context.vector[right], m);
    for (size_t round = 0; round < 4; ++round) {
      uint32_t function = 0;
      if (operation == 0x5E000000u) {
        function = Choose(d[1], d[2], d[3]);
      } else if (operation == 0x5E001000u) {
        function = d[1] ^ d[2] ^ d[3];
      } else {
        function = Majority(d[1], d[2], d[3]);
      }
      const uint32_t temporary =
          function + RotateLeft32(d[0], 5) + n[0] + m[round];
      n[0] = d[3];
      d[3] = d[2];
      d[2] = RotateRight32(d[1], 2);
      d[1] = d[0];
      d[0] = temporary;
    }
    WriteWords(context.vector[destination], d);
    return true;
  }
  if (operation == 0x5E003000u) {
    uint64_t d[2] = {};
    uint64_t n[2] = {};
    uint64_t m[2] = {};
    std::memcpy(d, context.vector[destination], sizeof(d));
    std::memcpy(n, context.vector[left], sizeof(n));
    std::memcpy(m, context.vector[right], sizeof(m));
    const uint64_t next_first = d[1] ^ d[0] ^ m[0];
    const uint64_t next_second = n[0] ^ d[1] ^ m[1];
    d[0] = next_first;
    d[1] = next_second;
    std::memcpy(context.vector[destination], d, sizeof(d));
    return true;
  }
  if (operation == 0x5E201800u) {
    uint32_t d[4] = {};
    uint32_t m[4] = {};
    ReadWords(context.vector[destination], d);
    ReadWords(context.vector[left], m);
    d[0] = RotateLeft32(d[0] ^ m[1], 1);
    d[1] = RotateLeft32(d[1] ^ m[2], 1);
    d[2] = RotateLeft32(d[2] ^ m[3], 1);
    d[3] = RotateLeft32(d[3] ^ d[0], 1);
    WriteWords(context.vector[destination], d);
    return true;
  }
  if ((instruction & 0xFFFFFC00u) == 0x5E280800u) {
    uint32_t source = 0;
    std::memcpy(&source, context.vector[left], sizeof(source));
    std::memset(context.vector[destination], 0, 16);
    source = RotateRight32(source, 2);
    std::memcpy(context.vector[destination], &source, sizeof(source));
    return true;
  }
  return false;
}

bool ExecuteSha256(uint32_t instruction, A64ThreadContext& context) {
  const uint32_t operation = instruction & 0xFF20FC00u;
  if (operation != 0x5E004000u && operation != 0x5E005000u &&
      operation != 0x5E202800u && operation != 0x5E006000u) {
    return false;
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  uint32_t d[4] = {};
  uint32_t n[4] = {};
  uint32_t m[4] = {};
  ReadWords(context.vector[destination], d);
  ReadWords(context.vector[left], n);
  if (operation != 0x5E202800u) ReadWords(context.vector[right], m);
  if (operation == 0x5E004000u) {
    for (size_t round = 0; round < 4; ++round) {
      const uint32_t function =
          Choose(n[0], n[1], n[2]) + n[3] + Sha256BigSigma1(n[0]) +
          m[round];
      n[3] = n[2];
      n[2] = n[1];
      n[1] = n[0];
      n[0] = d[3] + function;
      const uint32_t next =
          function + Majority(d[0], d[1], d[2]) +
          Sha256BigSigma0(d[0]);
      d[3] = d[2];
      d[2] = d[1];
      d[1] = d[0];
      d[0] = next;
    }
    WriteWords(context.vector[destination], d);
    return true;
  }
  if (operation == 0x5E005000u) {
    for (size_t round = 0; round < 4; ++round) {
      const uint32_t function =
          Choose(d[0], d[1], d[2]) + d[3] + Sha256BigSigma1(d[0]) +
          m[round];
      d[3] = d[2];
      d[2] = d[1];
      d[1] = d[0];
      d[0] = n[3 - round] + function;
    }
    WriteWords(context.vector[destination], d);
    return true;
  }
  if (operation == 0x5E202800u) {
    d[0] += Sha256SmallSigma0(d[1]);
    d[1] += Sha256SmallSigma0(d[2]);
    d[2] += Sha256SmallSigma0(d[3]);
    d[3] += Sha256SmallSigma0(n[0]);
    WriteWords(context.vector[destination], d);
    return true;
  }
  d[0] += Sha256SmallSigma1(m[2]) + n[1];
  d[1] += Sha256SmallSigma1(m[3]) + n[2];
  d[2] += Sha256SmallSigma1(d[0]) + n[3];
  d[3] += Sha256SmallSigma1(d[1]) + m[0];
  WriteWords(context.vector[destination], d);
  return true;
}

bool ExecuteSha512(uint32_t instruction, A64ThreadContext& context) {
  const uint32_t operation = instruction & 0xFF20FC00u;
  if (operation != 0xCE208000u && operation != 0xCE208400u &&
      operation != 0xCE008000u && operation != 0xCE208800u) {
    return false;
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  uint64_t d[2] = {};
  uint64_t n[2] = {};
  uint64_t m[2] = {};
  std::memcpy(d, context.vector[destination], sizeof(d));
  std::memcpy(n, context.vector[left], sizeof(n));
  if (operation != 0xCE008000u) {
    std::memcpy(m, context.vector[right], sizeof(m));
  }
  if (operation == 0xCE208000u) {
    d[1] += (RotateRight64(m[1], 14) ^ RotateRight64(m[1], 18) ^
             RotateRight64(m[1], 41)) +
            ((m[1] & (n[0] ^ n[1])) ^ n[1]);
    const uint64_t sum = d[1] + m[0];
    d[0] += (RotateRight64(sum, 14) ^ RotateRight64(sum, 18) ^
             RotateRight64(sum, 41)) +
            ((sum & (m[1] ^ n[0])) ^ n[0]);
  } else if (operation == 0xCE208400u) {
    d[1] += (RotateRight64(m[0], 28) ^ RotateRight64(m[0], 34) ^
             RotateRight64(m[0], 39)) +
            ((n[0] & m[1]) | ((n[0] | m[1]) & m[0]));
    d[0] += (RotateRight64(d[1], 28) ^ RotateRight64(d[1], 34) ^
             RotateRight64(d[1], 39)) +
            ((d[1] & m[0]) | ((d[1] | m[0]) & m[1]));
  } else if (operation == 0xCE008000u) {
    d[0] += RotateRight64(d[1], 1) ^ RotateRight64(d[1], 8) ^ (d[1] >> 7);
    d[1] += RotateRight64(n[0], 1) ^ RotateRight64(n[0], 8) ^ (n[0] >> 7);
  } else {
    d[0] += (RotateRight64(n[0], 19) ^ RotateRight64(n[0], 61) ^
             (n[0] >> 6)) +
            m[0];
    d[1] += (RotateRight64(n[1], 19) ^ RotateRight64(n[1], 61) ^
             (n[1] >> 6)) +
            m[1];
  }
  std::memcpy(context.vector[destination], d, sizeof(d));
  return true;
}

bool ExecuteSha3(uint32_t instruction, A64ThreadContext& context) {
  const uint32_t ternary = instruction & 0xFFE00000u;
  const bool eor3 = ternary == 0xCE000000u;
  const bool bcax = ternary == 0xCE200000u;
  const bool rax1 = ternary == 0xCE600000u;
  const bool xar = (instruction & 0xFFC00C00u) == 0xCE800400u;
  if (!eor3 && !bcax && !rax1 && !xar) return false;
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  uint8_t output[16] = {};
  if (eor3 || bcax) {
    const int addend = static_cast<int>((instruction >> 10) & 0x1Fu);
    for (size_t index = 0; index < sizeof(output); ++index) {
      output[index] =
          bcax ? context.vector[left][index] ^
                     (context.vector[right][index] &
                      ~context.vector[addend][index])
               : context.vector[left][index] ^
                     context.vector[right][index] ^
                     context.vector[addend][index];
    }
  } else {
    uint64_t inputs[4] = {};
    std::memcpy(inputs, context.vector[left], 16);
    std::memcpy(inputs + 2, context.vector[right], 16);
    for (size_t lane = 0; lane < 2; ++lane) {
      uint64_t value = inputs[lane] ^ inputs[2 + lane];
      if (rax1) {
        value = inputs[lane] ^
                ((inputs[2 + lane] << 1) | (inputs[2 + lane] >> 63));
      } else {
        const unsigned amount = (instruction >> 10) & 0x3Fu;
        value = amount == 0 ? value : RotateRight64(value, amount);
      }
      std::memcpy(output + lane * sizeof(value), &value, sizeof(value));
    }
  }
  std::memcpy(context.vector[destination], output, sizeof(output));
  return true;
}

uint16_t PolynomialMultiply8(uint8_t left, uint8_t right) {
  uint16_t result = 0;
  for (unsigned left_bit = 0; left_bit < 8; ++left_bit) {
    if ((left & (1u << left_bit)) == 0) continue;
    for (unsigned right_bit = 0; right_bit < 8; ++right_bit) {
      if ((right & (1u << right_bit)) != 0) {
        result ^= static_cast<uint16_t>(1u << (left_bit + right_bit));
      }
    }
  }
  return result;
}

unsigned __int128 PolynomialMultiply64(uint64_t left, uint64_t right) {
  unsigned __int128 result = 0;
  for (unsigned bit = 0; bit < 64; ++bit) {
    if ((right & (uint64_t{1} << bit)) != 0) {
      result ^= static_cast<unsigned __int128>(left) << bit;
    }
  }
  return result;
}

bool ExecutePmull(A64ThreadContext& context, uint32_t instruction) {
  const uint32_t operation = instruction & 0xFFE0FC00u;
  const bool double_lane =
      operation == 0x0EE0E000u || operation == 0x4EE0E000u;
  const bool upper = operation == 0x4E20E000u || operation == 0x4EE0E000u;
  if (!double_lane && operation != 0x0E20E000u &&
      operation != 0x4E20E000u) {
    return false;
  }
  const int destination = static_cast<int>(instruction & 0x1Fu);
  const int left = static_cast<int>((instruction >> 5) & 0x1Fu);
  const int right = static_cast<int>((instruction >> 16) & 0x1Fu);
  uint8_t output[16] = {};
  if (double_lane) {
    uint64_t a = 0;
    uint64_t b = 0;
    const size_t offset = upper ? sizeof(uint64_t) : 0;
    std::memcpy(&a, context.vector[left] + offset, sizeof(a));
    std::memcpy(&b, context.vector[right] + offset, sizeof(b));
    const unsigned __int128 product = PolynomialMultiply64(a, b);
    std::memcpy(output, &product, sizeof(output));
  } else {
    const size_t input_offset = upper ? 8u : 0;
    for (size_t lane = 0; lane < 8; ++lane) {
      const uint16_t product = PolynomialMultiply8(
          context.vector[left][input_offset + lane],
          context.vector[right][input_offset + lane]);
      std::memcpy(output + lane * 2, &product, sizeof(product));
    }
  }
  std::memcpy(context.vector[destination], output, sizeof(output));
  return true;
}

bool ExecuteAes(uint32_t instruction, A64ThreadContext& context) {
  const uint32_t operation = instruction & 0xFF3FFC00u;
  if (operation != 0x4E284800u && operation != 0x4E285800u &&
      operation != 0x4E286800u && operation != 0x4E287800u) {
    return false;
  }
  ExecuteAesRound(context, instruction,
                  static_cast<uint8_t>((instruction >> 12) & 0xFu));
  return true;
}

}  // namespace

A64CryptoResult ExecuteA64CryptoInstruction(A64ThreadContext& context,
                                            uint32_t instruction) {
  if (ExecutePmull(context, instruction)) return A64CryptoResult::kExecuted;
  if (ExecuteAes(instruction, context)) return A64CryptoResult::kExecuted;
  if (ExecuteSha1(instruction, context) ||
      ExecuteSha256(instruction, context) ||
      ExecuteSha512(instruction, context) ||
      ExecuteSha3(instruction, context)) {
    return A64CryptoResult::kExecuted;
  }
  return A64CryptoResult::kNotHandled;
}

}  // namespace nestvm::nativevm
