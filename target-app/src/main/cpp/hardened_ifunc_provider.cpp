extern "C" int ExternalIfuncImplementation() {
  return 700;
}

extern "C" void* ExternalIfuncResolver() {
  return reinterpret_cast<void*>(&ExternalIfuncImplementation);
}

extern "C" int ExternalIfunc()
    __attribute__((ifunc("ExternalIfuncResolver")));
