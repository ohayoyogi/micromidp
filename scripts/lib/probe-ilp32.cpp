// The generators must link AND execute with the same 32-bit ABI as the VM.
static_assert(sizeof(void*) == 4, "phoneME requires 32-bit pointers");
static_assert(sizeof(long) == 4, "phoneME requires ILP32");
int main() { return 0; }
