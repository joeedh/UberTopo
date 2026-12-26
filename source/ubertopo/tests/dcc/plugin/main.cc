extern "C" __declspec(dllimport) int ut_plugin_main(int argc, char **argv);

int main(int argc, char **argv)
{
  return ut_plugin_main(argc, argv);
}
