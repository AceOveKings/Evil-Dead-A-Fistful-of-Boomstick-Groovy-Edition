using System;
using System.Runtime.InteropServices;
using System.Windows.Forms;
namespace EvilDead {
// Use the Windows shell folder picker so a player can paste an extraction path.
internal static class Folder {
    [ComImport, Guid("DC1C5A9C-E88A-4DDE-A5A1-60F82A20AEF7")]
    class FileOpenDialog {}
    [ComImport, Guid("42F85136-DB7E-439C-85F1-E4075D135FC8"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IFileDialog {
        [PreserveSig] int Show(IntPtr parent);
        void SetFileTypes(uint count,IntPtr types);
        void SetFileTypeIndex(uint index);
        void GetFileTypeIndex(out uint index);
        void Advise(IntPtr sink,out uint id);
        void Unadvise(uint id);
        void SetOptions(uint options);
        void GetOptions(out uint options);
        void SetDefaultFolder(IShellItem item);
        void SetFolder(IShellItem item);
        void GetFolder(out IShellItem item);
        void GetCurrentSelection(out IShellItem item);
        void SetFileName([MarshalAs(UnmanagedType.LPWStr)]string name);
        void GetFileName(out IntPtr name);
        void SetTitle([MarshalAs(UnmanagedType.LPWStr)]string caption);
        void SetOkButtonLabel([MarshalAs(UnmanagedType.LPWStr)]string label);
        void SetFileNameLabel([MarshalAs(UnmanagedType.LPWStr)]string label);
        void GetResult(out IShellItem item);
    }
    [ComImport, Guid("43826D1E-E718-42EE-BC55-A1E261C37BFE"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IShellItem {
        void BindToHandler(IntPtr context, ref Guid handler, ref Guid iid,out IntPtr result);
        void GetParent(out IShellItem item);
        void GetDisplayName(uint kind,out IntPtr value);
    }
    public static string Choose(Form parent){
        try{
            IFileDialog picker=(IFileDialog)new FileOpenDialog();
            IShellItem item=null;
            IntPtr name=IntPtr.Zero;
            try{
                uint flags;
                picker.GetOptions(out flags);
                picker.SetOptions(flags | 0x20u | 0x40u | 0x800u | 0x02000000u);
                picker.SetTitle("Select the Xbox folder containing Default.xbe");
                picker.SetOkButtonLabel("Use this folder");
                int hr=picker.Show(parent.Handle);
                if(hr==unchecked((int)0x800704c7))return null;
                Marshal.ThrowExceptionForHR(hr);
                picker.GetResult(out item);
                item.GetDisplayName(0x80058000u,out name);
                return Marshal.PtrToStringUni(name);
            }finally{
                if(name!=IntPtr.Zero)Marshal.FreeCoTaskMem(name);
                if(item!=null)Marshal.ReleaseComObject(item);
                Marshal.ReleaseComObject(picker);
            }
        }catch(COMException){
            using(var picker=new FolderBrowserDialog()){
                picker.ShowNewFolderButton=false;
                picker.Description="Select the Xbox folder containing Default.xbe";
                return picker.ShowDialog(parent)==DialogResult.OK?picker.SelectedPath:null;
            }
        }
    }
}
}
