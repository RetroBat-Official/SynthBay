// Calls the DLL like a C# host program would: .NET Framework 4.0, x64, STA main thread.
// WARNING: creates the port, then removes it.
// Usage: CSharpTest.exe <DLL path> <ROM folder> <log path>

using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

static class Program
{
    // The DLL name is not fixed, so it is loaded from a path instead of DllImport.
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr LoadLibrary(string path);

    [DllImport("kernel32", CharSet = CharSet.Ansi, SetLastError = true)]
    static extern IntPtr GetProcAddress(IntPtr module, string name);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
    delegate int SetLogFn(string path, int level);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
    delegate int StartFn(int mode, string dataPath, string portName);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
    delegate int GetPortInfoFn(StringBuilder name, int nameChars, out int number);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl, CharSet = CharSet.Unicode)]
    delegate int GetLastErrorFn(StringBuilder buffer, int bufferChars);

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    delegate int StopFn();

    static IntPtr module;

    static T Get<T>(string name) where T : class
    {
        IntPtr address = GetProcAddress(module, name);
        if (address == IntPtr.Zero)
            throw new Win32Exception();
        return (T)(object)Marshal.GetDelegateForFunctionPointer(address, typeof(T));
    }

    [STAThread]
    static int Main(string[] args)
    {
        const int Mt32 = 0, Ok = 0;

        module = LoadLibrary(args[0]);
        if (module == IntPtr.Zero)
            throw new Win32Exception();

        Console.WriteLine("64-bit: {0}, apartment: {1}, runtime: {2}",
            Environment.Is64BitProcess, Thread.CurrentThread.GetApartmentState(), Environment.Version);

        Console.WriteLine("SetLog: {0}", Get<SetLogFn>("Synth_SetLog")(args[2], 3));

        int code = Get<StartFn>("Synth_Start")(Mt32, args[1], null);
        StringBuilder text = new StringBuilder(1024);
        Get<GetLastErrorFn>("Synth_GetLastError")(text, text.Capacity);
        Console.WriteLine("Start: {0} {1}", code, text);
        if (code != Ok)
            return code;

        int number = -1;
        int info = Get<GetPortInfoFn>("Synth_GetPortInfo")(text, text.Capacity, out number);
        Console.WriteLine("GetPortInfo: {0}, name: {1}, number: {2}", info, text, number);

        int stop = Get<StopFn>("Synth_Stop")();
        Console.WriteLine("Stop: {0}", stop);
        return info != Ok ? info : stop;
    }
}
