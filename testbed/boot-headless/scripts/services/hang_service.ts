// Standalone worker service containing an intentional infinite loop (F4 verification).

function createService() {
  const S = {
    spin_forever() {
      while (true) {}
    },
  };
  return S;
}
