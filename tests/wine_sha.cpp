// La huella SHA-256 (bcrypt) contra valores conocidos. Se ejecuta con wine o en Windows.
#include <cstdio>
#include "../src/setup.h"

static int Run(const char* data, size_t n, const char* expected) {
    wchar_t dir[MAX_PATH], path[MAX_PATH];
    GetTempPathW(MAX_PATH, dir);
    GetTempFileNameW(dir, L"sha", 0, path);
    HANDLE f = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    DWORD w = 0;
    if (n) WriteFile(f, data, static_cast<DWORD>(n), &w, nullptr);
    const bool ok = setupc::SameHash(setup::Sha256(f), expected);
    CloseHandle(f);
    DeleteFileW(path);
    if (!ok) printf("MAL: huella de \"%s\"\n", data);
    return ok ? 0 : 1;
}

int main() {
    int fails = 0;
    fails += Run("", 0, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    fails += Run("abc", 3, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    fails += Run(two, 56, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    printf("3 huellas, %d fallos\n", fails);
    return fails;
}
