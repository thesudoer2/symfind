extern "C" int symfind_imported();

extern "C" int symfind_exported()
{
    return symfind_imported();
}
