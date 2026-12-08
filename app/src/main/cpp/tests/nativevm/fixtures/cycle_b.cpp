extern "C" int CycleA(int value);

extern "C" __attribute__((visibility("default"))) int CycleB(int value) {
  return CycleA(value) + 2;
}
