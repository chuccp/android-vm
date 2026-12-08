extern "C" int CycleB(int value);

extern "C" __attribute__((visibility("default"))) int CycleA(int value) {
  return value + 1;
}

extern "C" __attribute__((visibility("default"))) int CycleAThroughB(
    int value) {
  return CycleB(value) + 1;
}
