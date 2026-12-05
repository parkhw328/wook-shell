namespace {
struct PermissionTestHandle {
    HANDLE value{};
    ~PermissionTestHandle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
};
// Exercise the real Client while its calling thread cannot use Administrators
// or privileged file access. CreateProcess still uses the process token; run
// the driver from a standard Windows account to cover the SSH child as well.
struct NonAdminCaller {
    PermissionTestHandle token;
    NonAdminCaller() {
        PermissionTestHandle process;
        require(OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &process.value), "open permission-test token");
        DWORD size{};
        GetTokenInformation(process.value, TokenUser, nullptr, 0, &size);
        require(size != 0, "permission-test user size");
        std::vector<BYTE> user(size);
        require(GetTokenInformation(process.value, TokenUser, user.data(), size, &size), "permission-test user");
        require(!IsWellKnownSid(reinterpret_cast<TOKEN_USER *>(user.data())->User.Sid, WinLocalSystemSid),
            "Run SFTP permission tests as a Windows user, not LocalSystem");
        BYTE administrators[SECURITY_MAX_SID_SIZE]; size = sizeof(administrators);
        require(CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, administrators, &size), "administrators SID");
        SID_AND_ATTRIBUTES disabled{administrators, 0};
        require(CreateRestrictedToken(process.value, DISABLE_MAX_PRIVILEGE, 1, &disabled, 0, nullptr, 0, nullptr, &token.value),
            "remove administrator membership and privileges");
        require(ImpersonateLoggedOnUser(token.value), "apply non-administrator caller token");
        BOOL member = TRUE;
        if (!CheckTokenMembership(nullptr, administrators, &member) || member) {
            RevertToSelf();
            throw std::runtime_error("SFTP permission test must not retain administrator membership");
        }
    }
    ~NonAdminCaller() { RevertToSelf(); }
};
struct ReadOnlySource {
    std::wstring path;
    DWORD attributes;
    explicit ReadOnlySource(std::wstring p) : path(std::move(p)), attributes(GetFileAttributesW(path.c_str())) {
        require(attributes != INVALID_FILE_ATTRIBUTES && SetFileAttributesW(path.c_str(), attributes | FILE_ATTRIBUTE_READONLY),
            "make upload source read-only");
    }
    ~ReadOnlySource() { SetFileAttributesW(path.c_str(), attributes); }
};
void testNonAdminTransfer(const fs::path &root) {
    NonAdminCaller caller;
    ReadOnlySource source((root / L"payload.bin").wstring());
    {
        PermissionTestHandle writer{CreateFileW(source.path.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)};
        require(writer.value == INVALID_HANDLE_VALUE && GetLastError() == ERROR_ACCESS_DENIED,
            "upload fixture must reject local writes");
    }
    sftp::Client client(nullptr, nullptr, L"SFTP fixture", true);
    require(client.initialize() == L"/", "non-administrator SFTP initialization");
    auto progress = [](uint64_t done, uint64_t total) { require(done <= total, "non-administrator transfer progress"); };
    auto rejectsLocalFile = [&](const std::wstring &path, DWORD error) {
        bool rejected = false;
        try { client.upload(path, L"/standard-user.bin", false, progress); }
        catch (const std::exception &e) {
            auto message = std::string(e.what());
            rejected = message.find("Cannot open the local upload file") != std::string::npos &&
                message.find("Windows error " + std::to_string(error)) != std::string::npos;
        }
        require(rejected && client.usable(), "local upload failure must preserve Windows cause and connection");
        require(!client.exists(L"/standard-user.bin"), "failed local open must not create the remote destination");
    };
    rejectsLocalFile((root / L"missing-upload.bin").wstring(), ERROR_FILE_NOT_FOUND);
    {
        PermissionTestHandle locked{CreateFileW(source.path.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr)};
        require(locked.value != INVALID_HANDLE_VALUE, "lock upload fixture");
        rejectsLocalFile(source.path, ERROR_SHARING_VIOLATION);
    }
    client.upload(source.path, L"/standard-user.bin", false, progress);
    client.download(L"/standard-user.bin", (root / L"standard-user-copy.bin").wstring(), false, progress);
    require(client.usable(), "non-administrator transfers must preserve the connection");
    std::cout << "PASS: non-administrator caller, read-only upload source, local errors and retry\n";
}
}
