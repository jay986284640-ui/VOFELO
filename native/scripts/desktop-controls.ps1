Add-Type -AssemblyName System.Drawing
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using System.Drawing;
using System.Text;
using System.Collections.Generic;
public static class NativeCheck {
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern IntPtr FindWindow(string cls,string title);
 [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr parent,int id);
 [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
 [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr hwnd);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr hwnd,out int pid);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,StringBuilder text);
 [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll")] static extern bool PostMessage(IntPtr hwnd,uint msg,IntPtr w,IntPtr l);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr hwnd,StringBuilder text,int count);

 delegate bool ChildProc(IntPtr hwnd,IntPtr data);
 [DllImport("user32.dll")] static extern bool EnumWindows(ChildProc callback,IntPtr data);
 public static IntPtr WithControl(int pid,int control){
    IntPtr result=IntPtr.Zero;
    ChildProc find=(hwnd,data)=>{
        int owner;
        GetWindowThreadProcessId(hwnd,out owner);
        if(owner==pid && IsWindowVisible(hwnd) && GetDlgItem(hwnd,control)!=IntPtr.Zero){
            result=hwnd;return false;
        }
        return true;
    };
    EnumWindows(find,IntPtr.Zero);
    return result;
 }
 [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent,ChildProc callback,IntPtr data);
 [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr hwnd,IntPtr dc,uint flags);
 [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hwnd,out Rectangle rect);
 public static void Post(IntPtr hwnd,uint msg,int w) {
    if(!PostMessage(hwnd,msg,(IntPtr)w,IntPtr.Zero))throw new Exception("Post failed");
 }
 public static void Drag(IntPtr hwnd,int x,int y,int endX,int endY) {
    SendMessage(hwnd,0x201,(IntPtr)1,(IntPtr)((y<<16)|x));
    SendMessage(hwnd,0x200,(IntPtr)1,(IntPtr)((endY<<16)|endX));
    SendMessage(hwnd,0x202,IntPtr.Zero,(IntPtr)((endY<<16)|endX));
 }
 public static IntPtr Owned(string cls,int pid) {
    var handle=FindWindow(cls,null);
    int owner;
    GetWindowThreadProcessId(handle,out owner);
    return owner==pid ? handle : IntPtr.Zero;
 }
 public static int Items(IntPtr dialog,int id) {
    return (int)SendMessage(GetDlgItem(dialog,id),0x18B,IntPtr.Zero,IntPtr.Zero);
 }
 public static void Focus(IntPtr dialog,int id) {
    SendMessage(dialog,0x28,GetDlgItem(dialog,id),(IntPtr)1);
 }
 public static void Click(IntPtr dialog,int id) {
    SendMessage(GetDlgItem(dialog,id),0xF5,IntPtr.Zero,IntPtr.Zero);
 }
 public static void Write(IntPtr dialog,int id,string value) {
    var edit=GetDlgItem(dialog,id);
    SendMessage(edit,0xB1,IntPtr.Zero,new IntPtr(-1));
    SendMessage(edit,0xC2,new IntPtr(1),new StringBuilder(value));
 }
 public static string Read(IntPtr dialog,int id) {
    var text = new StringBuilder(256);
    SendMessage(GetDlgItem(dialog,id),13,(IntPtr)256,text);
    return text.ToString();
 }
 public static string WindowText(IntPtr hwnd) { var text=new StringBuilder(512);GetWindowText(hwnd,text,text.Capacity);return text.ToString(); }
 public static string MessageText(IntPtr dialog) { var parts=new List<string>();ChildProc callback=(hwnd,data)=>{var value=WindowText(hwnd);if(!String.IsNullOrWhiteSpace(value))parts.Add(value);return true;};EnumChildWindows(dialog,callback,IntPtr.Zero);return String.Join(" | ",parts); }
 public static void Preview(IntPtr hwnd,string file) {
    Rectangle rect;
    GetClientRect(hwnd,out rect);
    using(var bitmap=new Bitmap(rect.Width,rect.Height)){
      using(var g=Graphics.FromImage(bitmap)){
        var dc=g.GetHdc();
        try { if(!PrintWindow(hwnd,dc,1))throw new Exception("PrintWindow"); }
        finally{g.ReleaseHdc(dc);}
      }
      bitmap.Save(file,System.Drawing.Imaging.ImageFormat.Png);
    }
 }
}
'@
function Wait-NativeCondition([scriptblock]$Predicate,[string]$Label) {
    for ($i=0; $i -lt 100; $i++) {
        if (& $Predicate) {return}
        Start-Sleep -Milliseconds 50
    }
    throw "Timeout: $Label"
}
