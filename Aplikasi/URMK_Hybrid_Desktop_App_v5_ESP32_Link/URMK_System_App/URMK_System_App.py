"""
URMK Unified Desktop App
Satu pintu untuk autentikasi Owner, pengelolaan USB/kunci, keamanan, dan simulasi robot.
Backend keamanan menggunakan urmk_stage2.py (challenge-response + sesi).
"""
import tkinter as tk
from tkinter import ttk, messagebox, filedialog, simpledialog
from pathlib import Path
import os, time, threading, shutil, hashlib, json

import urmk_stage2 as sec
import urmk_newusb as usbmod
import urmk_keygen as keymod
from urmk_fleet_manager import FleetManagerFrame
from urmk_robot_panel import RobotLinkFrame

BASE = Path(__file__).resolve().parent
BG = "#101820"
PANEL = "#192631"
FG = "#e8f0f5"
MUTED = "#9aabb8"
ACC = "#1f8a83"
WARN = "#d89b36"
RED = "#c65353"
GREEN = "#42ad79"

def roots():
    return sec.find_usb_roots()

def removable():
    try:
        return usbmod.list_removable_cached()
    except Exception:
        return []

class URMKApp(tk.Tk):
    def __init__(self):
        super().__init__()
        self.title("URMK Hybrid | Unified Desktop Control Center")
        self.geometry("1320x860")
        self.minsize(1080, 720)
        self.configure(bg=BG)
        self.usb_root = None
        self.auth_busy = False
        self.robot_xy = [2, 4]
        self.robot_running = False
        self.robot_dir = [0, 0]
        self.robot_battery = 100.0
        self.robot_distance = 0
        self.robot_estop = False
        self._style()
        self._layout()
        self.refresh_all()
        self.after(1500, self.refresh_status)
        self.after(2200, self.auto_scan_usb)
        self.protocol("WM_DELETE_WINDOW", self.on_close)

    def _style(self):
        st = ttk.Style(self)
        try: st.theme_use("clam")
        except Exception: pass
        st.configure("TNotebook", background=BG, borderwidth=0, tabmargins=(4, 6, 4, 0))
        st.configure("TNotebook.Tab", background="#1b2a35", foreground="#c6d2da", padding=(20, 12), font=("Segoe UI", 10, "bold"), borderwidth=0)
        st.map("TNotebook.Tab", background=[("selected", ACC), ("active", "#2b4350")], foreground=[("selected", "white"), ("active", "white")])
        st.configure("Treeview", background="#172630", foreground=FG, fieldbackground="#172630", rowheight=32, borderwidth=0, font=("Segoe UI", 9))
        st.configure("Treeview.Heading", background="#263947", foreground=FG, font=("Segoe UI", 9, "bold"), padding=(8, 9), relief="flat")
        st.map("Treeview", background=[("selected", "#245d62")], foreground=[("selected", "white")])
        st.configure("TCombobox", fieldbackground="#172630", foreground=FG, padding=7)
        st.configure("TEntry", fieldbackground="#172630", foreground=FG, padding=7)
        st.configure("TButton", padding=(12, 8), font=("Segoe UI", 9, "bold"))

    def label(self, parent, text, size=10, color=FG, bold=False):
        return tk.Label(parent, text=text, bg=parent.cget("bg"), fg=color,
                        font=("Segoe UI", size, "bold" if bold else "normal"))

    def card(self, parent, title):
        f=tk.Frame(parent,bg=PANEL,highlightthickness=1,highlightbackground="#2b3e4b")
        self.label(f,title,11, "#79c9c0",True).pack(anchor="w",padx=14,pady=(12,8))
        return f

    def _layout(self):
        header=tk.Frame(self,bg="#0b1218",height=86,highlightthickness=0); header.pack(fill="x")
        brand=tk.Frame(header,bg="#0b1218"); brand.pack(side="left",padx=22,pady=14)
        mark=tk.Frame(brand,bg="#1f8a83",width=46,height=46); mark.pack(side="left",padx=(0,12)); mark.pack_propagate(False)
        tk.Label(mark,text="U",bg="#1f8a83",fg="white",font=("Segoe UI",22,"bold")).pack(expand=True)
        titlebox=tk.Frame(brand,bg="#0b1218"); titlebox.pack(side="left")
        self.label(titlebox,"URMK CONTROL",17,"#f1bd62",True).pack(anchor="w")
        self.label(titlebox,"UNIVERSAL ROBOT MASTER KEY  •  HYBRID EDITION",9,MUTED,True).pack(anchor="w",pady=(2,0))
        self.header_state=tk.Label(header,text="MEMERIKSA SISTEM",bg="#0b1218",fg=WARN,font=("Segoe UI",10,"bold"))
        self.header_state.pack(side="right",padx=24)
        self.nb=ttk.Notebook(self); self.nb.pack(fill="both",expand=True,padx=22,pady=(12,16))
        self.pg_home= tk.Frame(self.nb,bg=BG); self.pg_usb=tk.Frame(self.nb,bg=BG)
        self.pg_keys=tk.Frame(self.nb,bg=BG); self.pg_robot=tk.Frame(self.nb,bg=BG)
        self.pg_security=tk.Frame(self.nb,bg=BG)
        self.pg_fleet=tk.Frame(self.nb,bg=BG)
        self.pg_esp=tk.Frame(self.nb,bg=BG)
        for page,name in [(self.pg_home,"Dashboard & Login"),(self.pg_usb,"Manajemen USB"),(self.pg_keys,"Manajemen Kunci"),(self.pg_fleet,"Hybrid Fleet"),(self.pg_esp,"Robot ESP32"),(self.pg_robot,"Robot Simulator"),(self.pg_security,"Keamanan & Audit")]:
            self.nb.add(page,text=name)
        self._home(); self._usb_page(); self._keys_page(); self._fleet_page(); self._esp_page(); self._robot_page(); self._security_page()
        footer=tk.Frame(self,bg="#0b1218"); footer.pack(fill="x")
        self.label(footer,"URMK Hybrid Desktop Simulator • Owner authorization is not a replacement for hardware safety systems",9,MUTED).pack(pady=8)

    def _home(self):
        p=self.pg_home
        self.label(p,"Pusat kendali autentikasi Owner",20,FG,True).pack(anchor="w",pady=(8,3))
        self.label(p,"Gunakan flashdisk URMK dan passphrase untuk membuka sesi robot.",10,MUTED).pack(anchor="w",pady=(0,16))
        row=tk.Frame(p,bg=BG); row.pack(fill="x")
        self.c_usb=self.card(row,"PERANGKAT USB"); self.c_usb.pack(side="left",fill="both",expand=True,padx=(0,8))
        self.c_sess=self.card(row,"STATUS SESI OWNER"); self.c_sess.pack(side="left",fill="both",expand=True,padx=8)
        self.c_trust=self.card(row,"KUNCI TEpercaya"); self.c_trust.pack(side="left",fill="both",expand=True,padx=(8,0))
        self.usb_summary=self.label(self.c_usb,"Belum dipindai",17,FG,True); self.usb_summary.pack(anchor="w",padx=14,pady=(0,14))
        self.session_summary=self.label(self.c_sess,"TERKUNCI",17,RED,True); self.session_summary.pack(anchor="w",padx=14,pady=(0,14))
        self.trust_summary=self.label(self.c_trust,"0 public key",17,FG,True); self.trust_summary.pack(anchor="w",padx=14,pady=(0,14))
        box=self.card(p,"AUTENTIKASI OWNER"); box.pack(fill="x",pady=16)
        form=tk.Frame(box,bg=PANEL); form.pack(fill="x",padx=14,pady=(0,14))
        self.usb_var=tk.StringVar()
        self.usb_combo=ttk.Combobox(form,textvariable=self.usb_var,state="readonly",width=55)
        self.usb_combo.grid(row=0,column=0,columnspan=2,sticky="ew",pady=5)
        tk.Button(form,text="SCAN USB",command=self.refresh_all,bg="#304957",fg="white",relief="flat").grid(row=0,column=2,padx=8)
        self.role_var=tk.StringVar(value="utama")
        tk.Radiobutton(form,text="Owner Utama",variable=self.role_var,value="utama",bg=PANEL,fg=FG,selectcolor=BG,activebackground=PANEL).grid(row=1,column=0,sticky="w",pady=5)
        tk.Radiobutton(form,text="Owner Cadangan",variable=self.role_var,value="cadangan",bg=PANEL,fg=FG,selectcolor=BG,activebackground=PANEL).grid(row=1,column=1,sticky="w",pady=5)
        self.pass_entry=tk.Entry(form,show="•",bg="#0e171e",fg=FG,insertbackground=FG,relief="flat",font=("Segoe UI",12))
        self.pass_entry.grid(row=2,column=0,columnspan=2,sticky="ew",ipady=8,pady=7)
        self.pass_entry.bind("<Return>",lambda e:self.authenticate())
        self.auth_btn=tk.Button(form,text="AUTHENTICATE OWNER",command=self.authenticate,bg=ACC,fg="white",font=("Segoe UI",10,"bold"),relief="flat",padx=20,pady=10)
        self.auth_btn.grid(row=2,column=2,padx=8)
        form.columnconfigure(0,weight=1); form.columnconfigure(1,weight=1)
        self.auth_msg=self.label(box,"Pilih USB, identitas Owner, lalu masukkan passphrase.",10,MUTED)
        self.auth_msg.pack(anchor="w",padx=14,pady=(0,12))
        actions=tk.Frame(p,bg=BG); actions.pack(fill="x")
        tk.Button(actions,text="BUKA ROBOT SIMULATOR",command=lambda:self.nb.select(self.pg_robot),bg="#304957",fg="white",relief="flat",padx=15,pady=10).pack(side="left")
        tk.Button(actions,text="AKHIRI SESI / LOGOUT",command=self.logout,bg=RED,fg="white",relief="flat",padx=15,pady=10).pack(side="left",padx=10)

    def _usb_page(self):
        p=self.pg_usb
        self.label(p,"Persiapan dan pemeliharaan flashdisk",19,FG,True).pack(anchor="w",pady=(8,14))
        self.usb_list=tk.Listbox(p,bg=PANEL,fg=FG,selectbackground=ACC,relief="flat",height=5,font=("Consolas",10))
        self.usb_list.pack(fill="x",pady=(0,8))
        bar=tk.Frame(p,bg=BG);bar.pack(fill="x")
        tk.Button(bar,text="SCAN DRIVE REMOVABLE",command=self.scan_removable,bg="#304957",fg="white",relief="flat").pack(side="left")
        tk.Button(bar,text="PILIH FOLDER URMK MANUAL",command=self.pick_usb,bg="#304957",fg="white",relief="flat").pack(side="left",padx=8)
        tk.Button(bar,text="BUAT FLASHDISK URMK BARU",command=self.create_usb_flow,bg=ACC,fg="white",relief="flat").pack(side="left",padx=8)
        tk.Button(bar,text="SALIN KUNCI CADANGAN",command=self.copy_backup_flow,bg="#304957",fg="white",relief="flat").pack(side="left")
        self.usb_log=tk.Text(p,bg="#0b1218",fg="#b9d2df",height=12,relief="flat",font=("Consolas",9))
        self.usb_log.pack(fill="both",expand=True,pady=12)
        self.scan_removable()

    def _keys_page(self):
        p=self.pg_keys
        self.label(p,"Kelola identitas kriptografi Owner",19,FG,True).pack(anchor="w",pady=(8,12))
        row=tk.Frame(p,bg=BG);row.pack(fill="x")
        self.key_drive=tk.StringVar()
        self.key_combo=ttk.Combobox(row,textvariable=self.key_drive,state="readonly",width=58)
        self.key_combo.pack(side="left",fill="x",expand=True)
        tk.Button(row,text="SCAN",command=self.refresh_all,bg="#304957",fg="white",relief="flat").pack(side="left",padx=8)
        self.key_report=tk.Text(p,bg="#0b1218",fg="#b9d2df",height=8,relief="flat",font=("Consolas",9))
        self.key_report.pack(fill="x",pady=10)
        form=self.card(p,"BUAT / GANTI PASANGAN KUNCI")
        form.pack(fill="x")
        inner=tk.Frame(form,bg=PANEL);inner.pack(fill="x",padx=14,pady=(0,12))
        self.which_var=tk.StringVar(value="Kunci Cadangan")
        ttk.Combobox(inner,textvariable=self.which_var,values=list(keymod.PAIRS),state="readonly",width=25).grid(row=0,column=0,sticky="w",pady=4)
        self.key_pw=tk.Entry(inner,show="•",bg="#0e171e",fg=FG,insertbackground=FG,relief="flat",width=35)
        self.key_pw.grid(row=1,column=0,sticky="w",pady=4,ipady=5)
        self.key_pw2=tk.Entry(inner,show="•",bg="#0e171e",fg=FG,insertbackground=FG,relief="flat",width=35)
        self.key_pw2.grid(row=2,column=0,sticky="w",pady=4,ipady=5)
        self.trust_var=tk.BooleanVar(value=True)
        tk.Checkbutton(inner,text="Perbarui trusted_keys setelah berhasil",variable=self.trust_var,bg=PANEL,fg=FG,selectcolor=BG,activebackground=PANEL).grid(row=3,column=0,sticky="w",pady=5)
        tk.Button(inner,text="BUAT KUNCI BARU",command=self.generate_key,bg=ACC,fg="white",relief="flat",padx=16,pady=8).grid(row=4,column=0,sticky="w",pady=6)
        self.label(inner,"Peringatan: mengganti private key lama membuat salinan lama tidak dapat digunakan lagi.",9,WARN).grid(row=5,column=0,sticky="w",pady=3)


    def _fleet_page(self):
        self.fleet_manager = FleetManagerFrame(
            self.pg_fleet, sec, BASE,
            lambda: Path(self.usb_var.get()) if self.usb_var.get() else self.usb_root,
            lambda: self.role_var.get()
        )
        # FleetManagerFrame is a ttk.Frame; it must be placed in its tab.
        self.fleet_manager.pack(fill="both", expand=True)

    def _esp_page(self):
        self.robot_link = RobotLinkFrame(self.pg_esp, self.fleet_manager, BASE)
        self.robot_link.pack(fill="both", expand=True)

    def _robot_page(self):
        p=self.pg_robot
        self.label(p,"Robot Simulator",19,FG,True).pack(anchor="w",pady=(8,4))
        self.robot_state=self.label(p,"TERKUNCI — autentikasi Owner diperlukan",12,RED,True);self.robot_state.pack(anchor="w",pady=(0,10))
        row=tk.Frame(p,bg=BG);row.pack(fill="both",expand=True)
        self.canvas=tk.Canvas(row,width=640,height=430,bg="#e6eff0",highlightthickness=0)
        self.canvas.pack(side="left",fill="both",expand=True)
        panel=tk.Frame(row,bg=PANEL);panel.pack(side="right",fill="y",padx=(12,0))
        self.robot_stats=self.label(panel,"Baterai: 100%\nJarak: 0\nPosisi: (2,4)",11,FG)
        self.robot_stats.pack(padx=18,pady=16)
        pad=tk.Frame(panel,bg=PANEL);pad.pack(padx=18,pady=5)
        for r,c,t,dx,dy in [(0,1,"▲",0,-1),(1,0,"◀",-1,0),(1,1,"■",0,0),(1,2,"▶",1,0),(2,1,"▼",0,1)]:
            tk.Button(pad,text=t,width=4,command=lambda x=dx,y=dy:self.move(x,y),bg="#304957",fg="white",relief="flat").grid(row=r,column=c,padx=3,pady=3)
        tk.Button(panel,text="EMERGENCY STOP",command=self.estop,bg=RED,fg="white",relief="flat",pady=8).pack(fill="x",padx=16,pady=12)
        tk.Button(panel,text="RESET E-STOP",command=self.reset_estop,bg=WARN,fg="black",relief="flat").pack(fill="x",padx=16)
        tk.Button(panel,text="ISI BATERAI",command=self.charge,bg="#304957",fg="white",relief="flat").pack(fill="x",padx=16,pady=8)
        self.robot_log=tk.Text(p,bg="#0b1218",fg="#b9d2df",height=6,relief="flat",font=("Consolas",9))
        self.robot_log.pack(fill="x",pady=10)
        self.draw_robot();self.after(500,self.robot_tick)

    def _security_page(self):
        p=self.pg_security
        self.label(p,"Status keamanan, trusted keys, pencabutan, dan audit",19,FG,True).pack(anchor="w",pady=(8,12))
        bar=tk.Frame(p,bg=BG);bar.pack(fill="x")
        tk.Button(bar,text="REFRESH STATUS",command=self.refresh_security,bg="#304957",fg="white",relief="flat").pack(side="left")
        tk.Button(bar,text="DAFTARKAN PUBLIC KEY USB",command=self.enroll,bg=ACC,fg="white",relief="flat").pack(side="left",padx=8)
        tk.Button(bar,text="LOGOUT",command=self.logout,bg=RED,fg="white",relief="flat").pack(side="left")
        self.security_text=tk.Text(p,bg="#0b1218",fg="#b9d2df",height=12,relief="flat",font=("Consolas",9))
        self.security_text.pack(fill="both",expand=True,pady=10)
        box=self.card(p,"CABUT KUNCI (REVOKE)")
        box.pack(fill="x")
        inner=tk.Frame(box,bg=PANEL);inner.pack(fill="x",padx=14,pady=(0,12))
        self.revoke_fp=tk.Entry(inner,bg="#0e171e",fg=FG,insertbackground=FG,relief="flat",width=55)
        self.revoke_fp.pack(side="left",ipady=6)
        tk.Button(inner,text="CABUT SIDIK JARI",command=self.revoke,bg=RED,fg="white",relief="flat").pack(side="left",padx=8)

    def log(self, widget, msg):
        widget.insert("end",time.strftime("[%H:%M:%S] ")+msg+"\n");widget.see("end")

    def refresh_all(self):
        rr=roots()
        media=removable()
        self.detected_media=media
        self.usb_combo["values"]=[str(x) for x in rr]
        self.key_combo["values"]=[str(x) for x in rr]
        if rr:
            if self.usb_var.get() not in [str(x) for x in rr]: self.usb_var.set(str(rr[0]))
            if self.key_drive.get() not in [str(x) for x in rr]: self.key_drive.set(str(rr[0]))
            self.usb_root=Path(self.usb_var.get())
            labels=[label for drive,label in media if any(str(x).lower().startswith(str(drive).lower().rstrip('\\')) for x in rr)]
            media_text=" | ".join(labels) if labels else ("; ".join(label for _,label in media) if media else "Tidak ada removable USB")
            self.usb_summary.config(text=f"{len(rr)} folder URMK • {media_text[:90]}",fg=GREEN if rr else WARN)
        else:
            media_text="; ".join(label for _,label in media) if media else "Tidak ada removable USB"
            self.usb_summary.config(text=f"Folder URMK tidak ditemukan • {media_text[:90]}",fg=WARN)
        self.trust_summary.config(text=f"{len(sec.load_trusted())} public key")
        self.refresh_security();self.refresh_keys_report()

    def auto_scan_usb(self):
        try:
            self.scan_removable(silent=True)
            self.refresh_all()
        except Exception:
            pass
        self.after(2500, self.auto_scan_usb)

    def refresh_status(self):
        ok,why,data=sec.check_session()
        if ok:
            self.session_summary.config(text="SESI AKTIF",fg=GREEN)
            self.header_state.config(text="OWNER ACCESS GRANTED",fg=GREEN)
            self.robot_state.config(text="AKTIF — perintah robot diizinkan",fg=GREEN)
        else:
            self.session_summary.config(text="TERKUNCI",fg=RED)
            self.header_state.config(text="SYSTEM LOCKED",fg=RED)
            self.robot_state.config(text="TERKUNCI — "+why,fg=RED)
            if self.robot_running:self.robot_running=False
        self.after(1500,self.refresh_status)

    def authenticate(self):
        if self.auth_busy:return
        val=self.usb_var.get()
        if not val:return messagebox.showwarning("URMK","Pilih flashdisk URMK terlebih dahulu.")
        pw=self.pass_entry.get();self.pass_entry.delete(0,"end")
        if not pw:return messagebox.showwarning("URMK","Passphrase wajib diisi.")
        self.auth_busy=True;self.auth_btn.config(state="disabled");self.auth_msg.config(text="Memverifikasi challenge-response...",fg=WARN)
        root=Path(val);role=self.role_var.get()
        def work():
            try: result=sec.authenticate(root,role,pw)
            except Exception as e: result=(False,str(e),None)
            self.after(0,lambda:self.auth_done(result))
        threading.Thread(target=work,daemon=True).start()

    def auth_done(self,result):
        self.auth_busy=False;self.auth_btn.config(state="normal")
        ok,msg,data=result
        self.auth_msg.config(text=("AUTENTIKASI BERHASIL — "+msg) if ok else ("DITOLAK — "+msg),fg=GREEN if ok else RED)
        if ok:
            self.log(self.robot_log,"Owner terautentikasi. Sesi sementara aktif.")
            self.nb.select(self.pg_robot)
        self.refresh_all()

    def logout(self):
        sec.close_session("logout");self.robot_running=False
        self.auth_msg.config(text="Sesi Owner telah diakhiri.",fg=WARN);self.refresh_status()
        self.log(self.robot_log,"Logout: sesi ditutup.")

    def scan_removable(self, silent=False):
        self.usb_list.delete(0,"end");self.drives=removable()
        for d,label in self.drives:self.usb_list.insert("end",label)
        if not silent: self.log(self.usb_log,f"Ditemukan {len(self.drives)} drive removable.")
    def pick_usb(self):
        d=filedialog.askdirectory(title="Pilih folder URMK pada flashdisk")
        if d:
            q=Path(d);q=q if q.name=="URMK" else q/"URMK"
            if not q.is_dir():messagebox.showerror("URMK","Folder URMK tidak ditemukan.");return
            self.usb_root=q;self.log(self.usb_log,f"Folder dipilih: {q}")
            self.refresh_all()
    def selected_drive(self):
        i=self.usb_list.curselection()
        if not i:raise ValueError("Pilih drive removable pada daftar.")
        return self.drives[i[0]][0]

    def create_usb_flow(self):
        try:
            drive=self.selected_drive()
            if usbmod.has_keys(drive) and not messagebox.askyesno("Peringatan","Drive ini sudah berisi kunci URMK. Kunci lama berpotensi tertimpa. Lanjutkan?"):return
            if not messagebox.askyesno("Konfirmasi","Buat folder URMK dan pasangan kunci utama + cadangan pada drive terpilih? Flashdisk TIDAK diformat."):return
            p1=simpledialog.askstring("Passphrase Owner Utama","Masukkan passphrase utama (minimal 10 karakter):",show="•",parent=self)
            if p1 is None:return
            p1b=simpledialog.askstring("Konfirmasi","Ulangi passphrase utama:",show="•",parent=self)
            if p1b is None:return
            p2=simpledialog.askstring("Passphrase Owner Cadangan","Masukkan passphrase cadangan yang BERBEDA:",show="•",parent=self)
            if p2 is None:return
            p2b=simpledialog.askstring("Konfirmasi","Ulangi passphrase cadangan:",show="•",parent=self)
            if p2b is None:return
            if p1!=p1b or p2!=p2b:raise ValueError("Konfirmasi passphrase tidak sama.")
            root,fp1,fp2=usbmod.create_new_usb(drive,p1,p2)
            added=usbmod.add_trusted(root)
            self.log(self.usb_log,f"Flashdisk URMK dibuat: {root}")
            self.log(self.usb_log,f"Fingerprint utama: {fp1}")
            self.log(self.usb_log,f"Fingerprint cadangan: {fp2}")
            self.log(self.usb_log,f"Public key baru didaftarkan: {added}")
            messagebox.showinfo("URMK","Flashdisk URMK baru berhasil disiapkan. Simpan kedua passphrase dengan aman.")
            self.refresh_all()
        except Exception as e:messagebox.showerror("URMK",str(e))

    def copy_backup_flow(self):
        try:
            drive=self.selected_drive()
            candidates=roots()
            if not candidates:raise ValueError("Colok flashdisk sumber yang berisi URMK/backup.")
            src=filedialog.askdirectory(title="Pilih folder URMK sumber (flashdisk lama)",parent=self)
            if not src:return
            srcp=Path(src);srcp=srcp if srcp.name=="URMK" else srcp/"URMK"
            if not srcp.is_dir():raise ValueError("Folder URMK sumber tidak ditemukan.")
            if srcp.parent.resolve()==Path(drive).resolve():raise ValueError("Sumber dan tujuan adalah drive yang sama.")
            if not messagebox.askyesno("Konfirmasi","Salin hanya folder URMK/backup ke drive tujuan?"):return
            dst=usbmod.copy_backup(srcp,drive)
            self.log(self.usb_log,f"Kunci cadangan tersalin dan terverifikasi: {dst}")
            messagebox.showinfo("URMK","Kunci cadangan berhasil disalin dan diverifikasi.")
            self.refresh_all()
        except Exception as e:messagebox.showerror("URMK",str(e))

    def refresh_keys_report(self):
        if not hasattr(self,"key_report"):return
        self.key_report.delete("1.0","end")
        r=Path(self.key_drive.get()) if self.key_drive.get() else None
        if not r:return
        a,b,same=keymod.check_pair(r)
        self.key_report.insert("end",f"Owner utama    : {a or 'BELUM ADA'}\nOwner cadangan : {b or 'BELUM ADA'}\n")
        self.key_report.insert("end",f"Status pasangan: {'SAMA — PERLU DIGANTI' if same else ('BERBEDA' if a and b else 'TIDAK LENGKAP')}\n")
        self.key_report.insert("end",f"Trusted keys robot: {len(sec.load_trusted())}\n")
    def generate_key(self):
        try:
            root=Path(self.key_drive.get());label=self.which_var.get();pw=self.key_pw.get();pw2=self.key_pw2.get()
            if not root.is_dir():raise ValueError("Pilih flashdisk terlebih dahulu.")
            if pw!=pw2:raise ValueError("Konfirmasi passphrase tidak sama.")
            folder,priv,_=keymod.PAIRS[label]
            if (root/folder/priv).exists() and not messagebox.askyesno("Konfirmasi","Kunci lama akan ditimpa. Lanjutkan?"):return
            fp=keymod.generate_pair(root,label,pw)
            self.key_pw.delete(0,"end");self.key_pw2.delete(0,"end")
            if self.trust_var.get():keymod.update_trusted(root)
            messagebox.showinfo("URMK",f"Kunci berhasil dibuat.\nFingerprint: {fp}")
            self.refresh_all()
        except Exception as e:messagebox.showerror("URMK",str(e))

    def enroll(self):
        val=self.usb_var.get()
        if not val:return messagebox.showwarning("URMK","Pilih USB URMK di Dashboard terlebih dahulu.")
        root=Path(val)
        if not messagebox.askyesno("Daftarkan kunci","Tambahkan public key dari USB ini ke daftar trusted_keys?"):return
        try:
            n=usbmod.add_trusted(root)
            messagebox.showinfo("URMK",f"{n} public key baru didaftarkan.")
            self.refresh_all()
        except Exception as e:messagebox.showerror("URMK",str(e))

    def revoke(self):
        fp=self.revoke_fp.get().strip()
        if not fp:return
        if not messagebox.askyesno("Cabut kunci","Kunci ini tidak akan dapat digunakan lagi. Lanjutkan?"):return
        try:
            sec.ROBOT_DIR.mkdir(parents=True,exist_ok=True)
            with open(sec.ROBOT_DIR/"revoked.txt","a",encoding="utf-8") as f:f.write(fp+" # dicabut "+time.strftime("%Y-%m-%d %H:%M")+"\n")
            try:
                active=json.loads(sec.session_path().read_text())
                if active.get("key_fp")==fp: sec.close_session("key_revoked")
            except (OSError,ValueError):
                pass
            self.revoke_fp.delete(0,"end");self.refresh_security()
            messagebox.showinfo("URMK","Sidik jari masuk daftar pencabutan.")
        except Exception as e:messagebox.showerror("URMK",str(e))

    def refresh_security(self):
        if not hasattr(self,"security_text"):return
        self.security_text.delete("1.0","end")
        ok,why,d=sec.check_session()
        self.security_text.insert("end",f"SESSION : {'AKTIF' if ok else 'TERKUNCI'} ({why})\n")
        self.security_text.insert("end",f"ROBOT ID: {sec.ROBOT_ID}\n")
        self.security_text.insert("end",f"SESSION DIR: {sec.session_dir()}\n")
        self.security_text.insert("end",f"TRUSTED KEYS: {len(sec.load_trusted())}\n")
        revoked=sec.load_revoked()
        self.security_text.insert("end",f"REVOKED KEYS: {len(revoked)}\n")
        for f in sorted(sec.TRUSTED_DIR.glob("*.pem")) if sec.TRUSTED_DIR.exists() else []:
            try:self.security_text.insert("end",f"  {f.name} | {sec.fp_of_public(sec.load_public(f))}\n")
            except Exception:pass
        self.security_text.insert("end","\n--- AUDIT LOG ---\n")
        audit=sec.ROBOT_DIR/"audit.log"
        if audit.exists():
            lines=audit.read_text(errors="replace").splitlines()
            self.security_text.insert("end","\n".join(lines[-100:]))
        else:self.security_text.insert("end","Belum ada catatan audit.")

    def move(self,dx,dy):
        ok,why,_=sec.check_session()
        if not ok:return self.log(self.robot_log,"DITOLAK: "+why)
        if self.robot_estop:return self.log(self.robot_log,"DITOLAK: Emergency Stop aktif.")
        if self.robot_battery<=0:return self.log(self.robot_log,"DITOLAK: baterai habis.")
        if dx==dy==0:self.robot_running=False;self.log(self.robot_log,"Robot berhenti.");return
        self.robot_dir=[dx,dy];self.robot_running=True;self.log(self.robot_log,"Perintah gerak diterima.")
    def estop(self):
        self.robot_estop=True;self.robot_running=False;self.log(self.robot_log,"EMERGENCY STOP AKTIF.")
    def reset_estop(self):
        self.robot_estop=False;self.log(self.robot_log,"Emergency Stop direset.")
    def charge(self):self.robot_battery=100;self.log(self.robot_log,"Baterai penuh.")
    def robot_tick(self):
        ok,why,_=sec.check_session()
        if self.robot_running and ok and not self.robot_estop:
            nx=self.robot_xy[0]+self.robot_dir[0];ny=self.robot_xy[1]+self.robot_dir[1]
            obstacles={(6,2),(6,3),(6,4),(9,6),(10,6),(11,2)}
            if not (0<=nx<16 and 0<=ny<10) or (nx,ny) in obstacles:
                self.robot_running=False;self.log(self.robot_log,"Sensor mendeteksi rintangan.")
            else:
                self.robot_xy=[nx,ny];self.robot_distance+=1
                self.robot_battery=max(0,self.robot_battery-.8)
        self.draw_robot()
        self.robot_stats.config(text=f"Baterai: {self.robot_battery:.0f}%\nJarak: {self.robot_distance} sel\nPosisi: {tuple(self.robot_xy)}")
        self.after(500,self.robot_tick)
    def draw_robot(self):
        c=self.canvas;c.delete("all");w,h=640,400;cell=40
        for x in range(17):c.create_line(x*cell,0,x*cell,h,fill="#cbd9dc")
        for y in range(11):c.create_line(0,y*cell,w,y*cell,fill="#cbd9dc")
        for x,y in {(6,2),(6,3),(6,4),(9,6),(10,6),(11,2)}:c.create_rectangle(x*cell,y*cell,(x+1)*cell,(y+1)*cell,fill="#58717a",outline="")
        x,y=self.robot_xy;color="#c65353" if self.robot_estop else "#1f8a83"
        c.create_oval(x*cell+6,y*cell+6,(x+1)*cell-6,(y+1)*cell-6,fill=color,outline="")
        c.create_text(320,418,text="SIMULASI GRID • PERINTAH GERAK MEMERLUKAN SESI OWNER AKTIF",fill="#536a70",font=("Segoe UI",8,"bold"))
    def on_close(self):
        # Jangan menghapus sesi saat jendela ditutup; pengguna dapat memilih Logout eksplisit.
        self.destroy()

if __name__=="__main__":
    import faulthandler, sys
    # Diagnostik: jika startup macet >20 detik, cetak lokasi macet ke konsol.
    faulthandler.dump_traceback_later(20, exit=False)
    print("URMK: memulai aplikasi...", flush=True)
    app=URMKApp()
    faulthandler.cancel_dump_traceback_later()
    print("URMK: jendela siap.", flush=True)
    app.mainloop()
