extern "C" int ExternalIfuncImplementation() {
  return 700;
}

namespace {

int finalizer_count = 0;

}  // namespace

extern "C" void NoteGuestModuleFinalizer() {
  ++finalizer_count;
}

extern "C" int GuestModuleFinalizerCount() {
  return finalizer_count;
}

extern "C" void* ExternalIfuncResolver() {
  return reinterpret_cast<void*>(&ExternalIfuncImplementation);
}

extern "C" int ExternalIfunc()
    __attribute__((ifunc("ExternalIfuncResolver")));
