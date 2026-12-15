extern "C" int symfind_imported();

extern "C" int symfind_exported()
{
    return symfind_imported();
}

int symfind_cpp_fixture(int value)
{
    return value;
}
