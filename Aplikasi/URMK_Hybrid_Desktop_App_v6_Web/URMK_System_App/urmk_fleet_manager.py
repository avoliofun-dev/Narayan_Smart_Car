"""
URMK Hybrid Fleet Manager — desktop-only fleet and robot identity simulator.
The fleet authorization layer is a prototype and must not be connected to physical actuators.
"""
import base64, hashlib, hmac, json, os, time, uuid
from pathlib import Path
import tkinter as tk
from tkinter import ttk, messagebox, simpledialog
from cryptography.hazmat.primitives import serialization
from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey, Ed25519PublicKey

def canonical(obj):
    return json.dumps(obj, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode("utf-8")

def fp_bytes(raw):
    h=hashlib.sha256(raw).hexdigest()[:24]
    return ":".join(h[i:i+4] for i in range(0,24,4))

def public_raw(pub):
    return pub.public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)

def public_pem(pub):
    return pub.public_bytes(serialization.Encoding.PEM, serialization.PublicFormat.SubjectPublicKeyInfo)

class FleetManagerFrame(ttk.Frame):
    def __init__(self, parent, security, base_dir, usb_root_getter, role_getter):
        super().__init__(parent)
        self.sec=security; self.base=Path(base_dir); self.usb_root_getter=usb_root_getter; self.role_getter=role_getter
        self.data_dir=self.base/"fleet_data"; self.robot_dir=self.data_dir/"robots"
        self.data_dir.mkdir(exist_ok=True); self.robot_dir.mkdir(exist_ok=True)
        self.registry_path=self.data_dir/"registry.json"
        self.registry=self._load_registry()
        self.fleet_manifest=None; self.fleet_root=None
        self._build()
        self.refresh()
        self.after(2500,self._tick)

    def _load_registry(self):
        try:
            d=json.loads(self.registry_path.read_text(encoding="utf-8"))
            if isinstance(d,dict) and isinstance(d.get("robots"),list): return d
        except Exception: pass
        return {"version":1,"robots":[],"revoked_fleets":[]}

    def _save(self):
        tmp=self.registry_path.with_suffix(".tmp")
        tmp.write_text(json.dumps(self.registry,indent=2,ensure_ascii=False),encoding="utf-8")
        os.replace(tmp,self.registry_path)

    def _build(self):
        self.configure(style="TFrame")
        head=tk.Frame(self,bg="#101820"); head.pack(fill="x",padx=18,pady=(16,10))
        title_row=tk.Frame(head,bg="#101820"); title_row.pack(fill="x")
        tk.Label(title_row,text="Hybrid Fleet",bg="#101820",fg="#f1f5f7",font=("Segoe UI",22,"bold")).pack(side="left")
        tk.Label(title_row,text="DESKTOP SIMULATOR",bg="#173b3b",fg="#83d6c9",font=("Segoe UI",8,"bold"),padx=10,pady=5).pack(side="left",padx=12,pady=5)
        tk.Label(head,text="Kelola identitas robot, distribusi otorisasi, dan operasi fleet dalam satu panel.",bg="#101820",fg="#9aabb8",font=("Segoe UI",10)).pack(anchor="w",pady=(4,0))
        status=tk.Frame(self,bg="#192631",highlightthickness=1,highlightbackground="#304653");status.pack(fill="x",padx=18,pady=5)
        self.master_usb_status=tk.Label(status,text="OWNER MASTER KEY USB: memindai...",bg="#192631",fg="#d89b36",font=("Segoe UI",9,"bold"),anchor="w")
        self.master_usb_status.pack(fill="x",padx=12,pady=(8,3))
        self.fleet_usb_status=tk.Label(status,text="FLEET OPERATION KEY USB: memindai...",bg="#192631",fg="#d89b36",font=("Segoe UI",9,"bold"),anchor="w")
        self.fleet_usb_status.pack(fill="x",padx=12,pady=(3,8))
        bar=tk.Frame(self,bg="#101820");bar.pack(fill="x",padx=18,pady=9)
        self.fleet_status=tk.Label(bar,text="Fleet Key: belum dimuat",bg="#101820",fg="#d89b36",font=("Segoe UI",10,"bold"))
        self.fleet_status.pack(side="left")
        tk.Button(bar,text="BUAT FLEET KEY DI USB",command=self.create_fleet_key,bg="#1f8a83",fg="white",relief="flat",padx=10,pady=7).pack(side="right",padx=3)
        tk.Button(bar,text="MUAT / VERIFIKASI FLEET KEY",command=self.load_fleet_key,bg="#304957",fg="white",relief="flat",padx=10,pady=7).pack(side="right",padx=3)
        body=tk.Frame(self,bg="#101820");body.pack(fill="both",expand=True,padx=18,pady=8)
        left=tk.Frame(body,bg="#192631",highlightthickness=1,highlightbackground="#304653");left.pack(side="left",fill="y",padx=(0,12))
        tk.Label(left,text="ROBOT REGISTRY",bg="#192631",fg="#79c9c0",font=("Segoe UI",11,"bold")).pack(anchor="w",padx=12,pady=10)
        self.tree=ttk.Treeview(left,columns=("id","state","task"),show="headings",height=15)
        for c,t,w in [("id","ROBOT ID",125),("state","STATUS",92),("task","TASK",115)]:
            self.tree.heading(c,text=t);self.tree.column(c,width=w,anchor="w")
        self.tree.pack(padx=8,pady=4,fill="y")
        form=tk.Frame(left,bg="#192631");form.pack(fill="x",padx=9,pady=8)
        self.robot_name=tk.Entry(form,bg="#0e171e",fg="#e8f0f5",insertbackground="white",relief="flat")
        self.robot_name.pack(fill="x",pady=3,ipady=5);self.robot_name.insert(0,"Robot Baru")
        tk.Button(form,text="＋ REGISTER ROBOT",command=self.register_robot,bg="#304957",fg="white",relief="flat").pack(fill="x",pady=3)
        tk.Button(form,text="AUTHORIZE ROBOT TERPILIH",command=self.authorize_selected,bg="#1f8a83",fg="white",relief="flat").pack(fill="x",pady=3)
        tk.Button(form,text="REVOKE OTORISASI ROBOT",command=self.revoke_selected,bg="#8d3945",fg="white",relief="flat").pack(fill="x",pady=3)
        tk.Button(form,text="HAPUS ROBOT SIMULASI",command=self.delete_selected,bg="#304957",fg="white",relief="flat").pack(fill="x",pady=3)
        right=tk.Frame(body,bg="#192631",highlightthickness=1,highlightbackground="#304653");right.pack(side="left",fill="both",expand=True)
        row=tk.Frame(right,bg="#192631");row.pack(fill="x",padx=12,pady=10)
        tk.Label(row,text="LOCAL ROBOT OPERATIONS",bg="#192631",fg="#79c9c0",font=("Segoe UI",11,"bold")).pack(side="left")
        self.summary=tk.Label(row,text="0 robot",bg="#192631",fg="#9aabb8");self.summary.pack(side="right")
        self.canvas=tk.Canvas(right,bg="#edf3f4",height=330,highlightthickness=0,bd=0);self.canvas.pack(fill="both",expand=True,padx=14,pady=8)
        self.canvas.bind("<Configure>",lambda e:self._draw())
        controls=tk.Frame(right,bg="#192631");controls.pack(fill="x",padx=12,pady=8)
        self.task=tk.StringVar(value="Patroli area")
        ttk.Combobox(controls,textvariable=self.task,state="readonly",values=["Patroli area","Pengantaran barang","Inspeksi fasilitas","Kembali ke docking"],width=22).pack(side="left",padx=3)
        tk.Button(controls,text="▶ START TASK",command=self.start_selected,bg="#1f8a83",fg="white",relief="flat").pack(side="left",padx=3)
        tk.Button(controls,text="■ STOP",command=self.stop_selected,bg="#304957",fg="white",relief="flat").pack(side="left",padx=3)
        tk.Button(controls,text="SIMULASIKAN USB DILEPAS",command=self.simulate_usb_removed,bg="#8d6530",fg="white",relief="flat").pack(side="right",padx=3)
        self.logbox=tk.Text(right,bg="#0b1218",fg="#b9d2df",height=7,relief="flat",font=("Consolas",9))
        self.logbox.pack(fill="x",padx=12,pady=(4,10))
        note=tk.Label(self,text="ℹ  Otorisasi robot disimpan lokal dan diverifikasi dengan public key Fleet. USB dapat dilepas setelah proses otorisasi. Simulasi ini bukan safety controller.",bg="#192631",fg="#e2b86c",wraplength=1100,justify="left",font=("Segoe UI",9),padx=12,pady=9)
        note.pack(fill="x",padx=18,pady=(0,14))

    def _log(self,msg):
        if hasattr(self,"logbox"):
            self.logbox.insert("end",time.strftime("[%H:%M:%S] ")+msg+"\n");self.logbox.see("end")
        try:
            self.sec.audit("FLEET_SIM",detail=msg.replace(" ","_")[:100])
        except Exception: pass

    def _selected(self):
        sel=self.tree.selection()
        if not sel: return None
        rid=sel[0]
        return next((r for r in self.registry["robots"] if r["robot_id"]==rid),None)

    def _owner_session(self):
        ok,why,data=self.sec.check_session()
        if not ok: raise RuntimeError("Sesi Owner tidak aktif: "+why)
        return data

    def _usb_root(self):
        p=self.usb_root_getter()
        if not p: raise RuntimeError("Pilih folder URMK pada USB di tab Dashboard/Manajemen USB.")
        p=Path(p)
        if p.name!="URMK" and (p/"URMK").is_dir(): p=p/"URMK"
        if not p.is_dir(): raise RuntimeError("Folder URMK tidak ditemukan.")
        return p

    def create_fleet_key(self):
        try:
            session=self._owner_session(); root=self._usb_root()
            role=self.role_getter()
            if role not in self.sec.KEYS: raise RuntimeError("Pilih Owner Utama/Cadangan terlebih dahulu.")
            folder,priv_name,pub_name=self.sec.KEYS[role]
            priv_path=root/folder/priv_name; pub_path=root/folder/pub_name
            if not priv_path.is_file() or not pub_path.is_file(): raise RuntimeError("Pasangan kunci Owner tidak lengkap pada USB.")
            owner_pw=simpledialog.askstring("Owner Master Key","Masukkan passphrase Owner untuk menandatangani Fleet Key:",show="•",parent=self)
            if owner_pw is None:return
            owner_private=serialization.load_pem_private_key(priv_path.read_bytes(),password=owner_pw.encode())
            owner_public=serialization.load_pem_public_key(pub_path.read_bytes())
            owner_fp=self.sec.fp_of_public(owner_public)
            if owner_fp!=session.get("key_fp"): raise RuntimeError("Fingerprint USB tidak cocok dengan sesi Owner aktif.")
            fleet_pw=simpledialog.askstring("Fleet Operation Key","Buat passphrase Fleet Key (minimal 10 karakter):",show="•",parent=self)
            if fleet_pw is None:return
            if len(fleet_pw)<10: raise RuntimeError("Passphrase Fleet Key minimal 10 karakter.")
            fleet_private=Ed25519PrivateKey.generate()
            priv_pem=fleet_private.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.BestAvailableEncryption(fleet_pw.encode()))
            pub=fleet_private.public_key();pub_pem=public_pem(pub)
            fleet_id="FLEET-"+uuid.uuid4().hex[:12].upper()
            payload={"version":1,"fleet_id":fleet_id,"owner_fp":owner_fp,"owner_role":role,"created_at":int(time.time()),
                     "fleet_public_pem":base64.b64encode(pub_pem).decode(),"fleet_public_fp":self.sec.fp_of_public(pub)}
            signature=owner_private.sign(canonical(payload)).hex()
            fleet_dir=root/"fleet";fleet_dir.mkdir(parents=True,exist_ok=True)
            if (fleet_dir/"fleet_operation_key.json").exists() and not messagebox.askyesno("Fleet Key sudah ada","Ganti Fleet Operation Key yang sudah ada? Lease robot yang ditandatangani kunci lama tidak otomatis ikut berubah."):
                return
            (fleet_dir/"fleet_operation_private.pem").write_bytes(priv_pem)
            try: os.chmod(fleet_dir/"fleet_operation_private.pem",0o600)
            except OSError: pass
            (fleet_dir/"fleet_operation_public.pem").write_bytes(pub_pem)
            (fleet_dir/"fleet_operation_key.json").write_text(json.dumps({**payload,"owner_signature":signature},indent=2),encoding="utf-8")
            self.fleet_manifest={**payload,"owner_signature":signature};self.fleet_root=root
            self.fleet_status.config(text=f"Fleet Key: {fleet_id} • VERIFIED / LOADED",fg="#42ad79")
            self._log(f"Fleet Operation Key dibuat dan disahkan Owner {owner_fp}.")
            self.refresh()
            messagebox.showinfo("URMK","Fleet Operation Key berhasil dibuat dan ditandatangani oleh Owner Master Key.")
        except Exception as e: messagebox.showerror("URMK Fleet",str(e))

    def load_fleet_key(self):
        try:
            root=self._usb_root(); path=root/"fleet"/"fleet_operation_key.json"
            if not path.is_file(): raise RuntimeError("Fleet Operation Key tidak ditemukan di URMK/fleet.")
            m=json.loads(path.read_text(encoding="utf-8"))
            payload={k:m[k] for k in ("version","fleet_id","owner_fp","owner_role","created_at","fleet_public_pem","fleet_public_fp")}
            trusted={fp for _,_,fp in self.sec.load_trusted()}
            if payload["owner_fp"] not in trusted: raise RuntimeError("Owner public key belum terdaftar sebagai trusted key.")
            owner_pub=next(pub for _,pub,fp in self.sec.load_trusted() if fp==payload["owner_fp"])
            owner_pub.verify(bytes.fromhex(m["owner_signature"]),canonical(payload))
            fleet_pub=serialization.load_pem_public_key(base64.b64decode(payload["fleet_public_pem"]))
            fleet_fp=self.sec.fp_of_public(fleet_pub)
            if fleet_fp!=payload["fleet_public_fp"]: raise RuntimeError("Fingerprint Fleet public key tidak cocok.")
            if not (root/"fleet"/"fleet_operation_private.pem").is_file(): raise RuntimeError("Private Fleet Key tidak ditemukan pada USB.")
            self.fleet_manifest={**payload,"owner_signature":m["owner_signature"]}
            self.fleet_root=root
            self.fleet_status.config(text=f"Fleet Key: {payload['fleet_id']} • VERIFIED / LOADED",fg="#42ad79")
            self._log(f"Fleet Key {payload['fleet_id']} diverifikasi dengan Owner signature.")
        except Exception as e:
            self.fleet_manifest=None;self.fleet_root=None
            self.fleet_status.config(text="Fleet Key: INVALID / NOT LOADED",fg="#c65353")
            messagebox.showerror("URMK Fleet",str(e))

    def register_robot(self):
        name=self.robot_name.get().strip() or "Robot"
        self._create_robot(name)

    def _create_robot(self,name,robot_id=None,extra=None):
        rid=robot_id or "ROBOT-"+uuid.uuid4().hex[:10].upper()
        pair=Ed25519PrivateKey.generate(); pub=pair.public_key()
        rdir=self.robot_dir/rid;rdir.mkdir(parents=True,exist_ok=True)
        priv=pair.private_bytes(serialization.Encoding.PEM,serialization.PrivateFormat.PKCS8,serialization.NoEncryption())
        pubpem=public_pem(pub)
        (rdir/"robot_identity_private.pem").write_bytes(priv);(rdir/"robot_identity_public.pem").write_bytes(pubpem)
        try: os.chmod(rdir/"robot_identity_private.pem",0o600)
        except OSError: pass
        record={"robot_id":rid,"name":name,"identity_fp":self.sec.fp_of_public(pub),"public_pem":base64.b64encode(pubpem).decode(),
                "x":1+len(self.registry["robots"])%8,"y":1+(len(self.registry["robots"])//8)%5,"status":"LOCKED","task":"Standby",
                "authorization":None,"distance":0,"battery":100,"created_at":int(time.time())}
        if extra: record.update(extra)
        self.registry["robots"].append(record);self._save();self._log(f"Robot {name} terdaftar: {rid} / {record['identity_fp']}")
        self.refresh()
        return record

    def register_physical(self,hw_id,name,transport,target,link_key_fp,verified):
        """Daftarkan (atau perbarui) robot ESP32 fisik. robot_id = ID perangkat (NR-...).
        Catatan: lease Fleet tetap hanya simulasi; firmware belum menegakkan lease."""
        info={"kind":"esp32","hw_id":hw_id,"transport":transport,"target":target,
              "link_key_fp":link_key_fp,"identity_verified":bool(verified),"last_seen":int(time.time())}
        existing=next((r for r in self.registry["robots"] if r["robot_id"]==hw_id),None)
        if existing:
            existing.update(info);existing["name"]=name;self._save()
            self._log(f"Robot fisik {hw_id} diperbarui ({'VERIFIED' if verified else 'UNVERIFIED'}).")
            self.refresh();return existing,False
        rec=self._create_robot(name,robot_id=hw_id,extra=info)
        return rec,True

    def authorize_selected(self):
        r=self._selected()
        if not r:return messagebox.showwarning("URMK","Pilih robot terlebih dahulu.")
        try:
            session=self._owner_session()
            if not self.fleet_manifest or not self.fleet_root: raise RuntimeError("Muat Fleet Operation Key terlebih dahulu.")
            if self.fleet_manifest["fleet_id"] in self.registry.get("revoked_fleets",[]): raise RuntimeError("Fleet Key sudah dicabut di registry lokal.")
            fp=session.get("key_fp")
            if fp!=self.fleet_manifest["owner_fp"]: raise RuntimeError("Owner yang aktif tidak cocok dengan Owner penerbit Fleet Key.")
            fleet_pw=simpledialog.askstring("Fleet Operation Key","Masukkan passphrase Fleet Key untuk menandatangani otorisasi robot:",show="•",parent=self)
            if fleet_pw is None:return
            priv_path=self.fleet_root/"fleet"/"fleet_operation_private.pem"
            fleet_priv=serialization.load_pem_private_key(priv_path.read_bytes(),password=fleet_pw.encode())
            fleet_pub=serialization.load_pem_public_key(base64.b64decode(self.fleet_manifest["fleet_public_pem"]))
            if public_raw(fleet_priv.public_key())!=public_raw(fleet_pub): raise RuntimeError("Private Fleet Key tidak cocok dengan sertifikat.")
            now=int(time.time())
            payload={"version":1,"robot_id":r["robot_id"],"robot_identity_fp":r["identity_fp"],"fleet_id":self.fleet_manifest["fleet_id"],
                     "owner_fp":fp,"scopes":["status.read","task.simulate"],"issued_at":now,"expires_at":now+int(self.sec.SESSION_TTL)}
            sig=fleet_priv.sign(canonical(payload))
            # Robot-side verifier: validate signature against its locally pinned Fleet public key.
            fleet_pub.verify(sig,canonical(payload))
            lease={**payload,"fleet_public_pem":self.fleet_manifest["fleet_public_pem"],"signature":sig.hex(),"verified_locally":True}
            # Pin the Fleet public key locally at the robot during this verified enrollment.
            r["trusted_fleet_public_pem"]=self.fleet_manifest["fleet_public_pem"]
            # Prove possession of this robot's unique identity private key.
            robot_priv=serialization.load_pem_private_key((self.robot_dir/r["robot_id"]/"robot_identity_private.pem").read_bytes(),password=None)
            robot_pub=serialization.load_pem_public_key(base64.b64decode(r["public_pem"]))
            robot_challenge=os.urandom(32)
            robot_pub.verify(robot_priv.sign(robot_challenge),robot_challenge)
            r["authorization"]=lease;r["status"]="AUTHORIZED";r["task"]="Standby";self._save()
            (self.robot_dir/r["robot_id"]/"authorization.json").write_text(json.dumps(lease,indent=2),encoding="utf-8")
            self._log(f"{r['robot_id']} menerima Local Operation Authorization; USB boleh dilepas.")
            self.refresh()
        except Exception as e: messagebox.showerror("URMK Authorization",str(e))

    def _lease_valid(self,r):
        lease=r.get("authorization")
        if not lease or r["robot_id"] in self.registry.get("revoked_robots",[]) or lease.get("fleet_id") in self.registry.get("revoked_fleets",[]): return False
        try:
            if int(time.time())>=int(lease["expires_at"]): return False
            if lease["robot_id"]!=r["robot_id"] or lease["robot_identity_fp"]!=r["identity_fp"]: return False
            pinned=r.get("trusted_fleet_public_pem")
            if not pinned or pinned!=lease["fleet_public_pem"]: return False
            pub=serialization.load_pem_public_key(base64.b64decode(pinned))
            # The pinned public key was accepted only after Owner-signature verification during authorization.
            pub.verify(bytes.fromhex(lease["signature"]),canonical({k:lease[k] for k in ("version","robot_id","robot_identity_fp","fleet_id","owner_fp","scopes","issued_at","expires_at")}))
            return True
        except Exception: return False

    def revoke_selected(self):
        r=self._selected()
        if not r:return
        if not messagebox.askyesno("Revoke Robot",f"Cabut otorisasi lokal {r['name']}?"):return
        self.registry.setdefault("revoked_robots",[])
        if r["robot_id"] not in self.registry["revoked_robots"]:self.registry["revoked_robots"].append(r["robot_id"])
        r["status"]="REVOKED";r["task"]="Safe stop";self._save();self._log(f"Otorisasi {r['robot_id']} dicabut pada simulator lokal.");self.refresh()

    def delete_selected(self):
        r=self._selected()
        if not r:return
        if not messagebox.askyesno("Hapus Robot",f"Hapus identitas simulasi {r['robot_id']}?"):return
        self.registry["robots"]=[x for x in self.registry["robots"] if x["robot_id"]!=r["robot_id"]]
        self._save();self._log(f"Robot {r['robot_id']} dihapus dari registry.");self.refresh()

    def simulate_usb_removed(self):
        if not self.fleet_manifest:return
        fid=self.fleet_manifest["fleet_id"]
        self.fleet_manifest=None;self.fleet_root=None
        self.fleet_status.config(text="Fleet Key: USB dilepas • local leases tetap diverifikasi",fg="#d89b36")
        self._log(f"USB/Fleet Key {fid} dilepas. Otorisasi lokal yang valid tetap berjalan.")
        self.refresh()

    def start_selected(self):
        r=self._selected()
        if not r:return
        if not self._lease_valid(r):
            r["status"]="LOCKED";self._save();self._log(f"Perintah ditolak untuk {r['robot_id']}: local authorization tidak valid/kedaluwarsa.");self.refresh();return
        r["status"]="RUNNING";r["task"]=self.task.get();self._save();self._log(f"{r['robot_id']} memulai simulasi tugas: {r['task']}");self.refresh()

    def stop_selected(self):
        r=self._selected()
        if not r:return
        r["status"]="AUTHORIZED" if self._lease_valid(r) else "LOCKED";r["task"]="Stopped";self._save();self._log(f"{r['robot_id']} dihentikan.");self.refresh()

    def refresh(self):
        if not hasattr(self,"tree"):return
        for i in self.tree.get_children():self.tree.delete(i)
        for r in self.registry["robots"]:
            if r.get("status") not in ("REVOKED","RUNNING") and not self._lease_valid(r):
                r["status"]="LOCKED"
            elif self._lease_valid(r) and r.get("status")=="LOCKED":
                r["status"]="AUTHORIZED"
            self.tree.insert("","end",iid=r["robot_id"],values=(r["robot_id"],r["status"],r.get("task","Standby")))
        self._save()
        self.summary.config(text=f"{len(self.registry['robots'])} robot • {sum(self._lease_valid(r) for r in self.registry['robots'])} authorized")
        self._draw()

    def _draw(self):
        c=self.canvas;c.delete("all");w=max(c.winfo_width(),500);h=300;cell=45
        for x in range(0,w,cell):c.create_line(x,0,x,h,fill="#d0dcdf")
        for y in range(0,h,cell):c.create_line(0,y,w,y,fill="#d0dcdf")
        robots=self.registry["robots"]
        for r in robots:
            x=int(r.get("x",1))*cell+cell/2;y=int(r.get("y",1))*cell+cell/2
            col="#d14c58" if r["status"] in ("LOCKED","REVOKED") else "#159b88" if r["status"]=="RUNNING" else "#367eb4"
            c.create_oval(x-15,y-15,x+15,y+15,fill=col,outline="#e2b86c" if r.get("kind")=="esp32" else "white",width=3)
            c.create_text(x,y+25,text=r["name"][:12],fill="#243b48",font=("Segoe UI",8,"bold"))
        if not robots:
            cx=max(c.winfo_width(),500)/2
            c.create_oval(cx-35,105,cx+35,175,outline="#8da5ad",width=2)
            c.create_text(cx,140,text="+",fill="#50727d",font=("Segoe UI",34,"normal"))
            c.create_text(cx,205,text="Belum ada robot terdaftar",fill="#314b56",font=("Segoe UI",13,"bold"))
            c.create_text(cx,232,text="Isi nama robot di panel kiri, lalu pilih REGISTER ROBOT untuk memulai.",fill="#58717a",font=("Segoe UI",9))

    def _scan_key_usb_status(self):
        """Pantau otomatis dua peran kunci pada semua removable drive."""
        try:
            from urmk_newusb import list_removable_cached
            drives=list_removable_cached()
        except Exception:
            drives=[]
        owner_hits=[]; fleet_hits=[]
        trusted={fp for _,_,fp in self.sec.load_trusted()}
        for drive,label in drives:
            root=Path(drive)/"URMK"
            if not root.is_dir(): continue
            primary_priv=root/"owner"/"owner_primary_private.pem"
            primary_pub=root/"owner"/"owner_primary_public.pem"
            if primary_priv.is_file() and primary_pub.is_file():
                try:
                    pub=serialization.load_pem_public_key(primary_pub.read_bytes())
                    fp=self.sec.fp_of_public(pub)
                    state="TRUSTED" if fp in trusted else "BELUM TRUSTED"
                    owner_hits.append(f"{label} | {state} | FP {fp}")
                except Exception:
                    owner_hits.append(f"{label} | FILE KUNCI RUSAK / TIDAK VALID")
            manifest=root/"fleet"/"fleet_operation_key.json"
            if manifest.is_file():
                try:
                    m=json.loads(manifest.read_text(encoding="utf-8"))
                    payload={k:m[k] for k in ("version","fleet_id","owner_fp","owner_role","created_at","fleet_public_pem","fleet_public_fp")}
                    if payload["owner_fp"] not in trusted: raise ValueError("Owner belum trusted")
                    owner_pub=next(pub for _,pub,fp in self.sec.load_trusted() if fp==payload["owner_fp"])
                    owner_pub.verify(bytes.fromhex(m["owner_signature"]),canonical(payload))
                    fleet_pub=serialization.load_pem_public_key(base64.b64decode(payload["fleet_public_pem"]))
                    if self.sec.fp_of_public(fleet_pub)!=payload["fleet_public_fp"]: raise ValueError("Fingerprint tidak cocok")
                    fleet_hits.append(f"{label} | VERIFIED | {payload['fleet_id']}")
                except Exception as e:
                    fleet_hits.append(f"{label} | TIDAK VALID: {str(e)[:70]}")
        self.master_usb_status.config(text="OWNER MASTER KEY USB: "+("; ".join(owner_hits) if owner_hits else "tidak terdeteksi"),fg="#42ad79" if owner_hits else "#d89b36")
        self.fleet_usb_status.config(text="FLEET OPERATION KEY USB: "+("; ".join(fleet_hits) if fleet_hits else "tidak terdeteksi"),fg="#42ad79" if fleet_hits and all("VERIFIED" in x for x in fleet_hits) else "#d89b36")

    def _tick(self):
        self._scan_key_usb_status()
        changed=False
        for r in self.registry["robots"]:
            if r.get("status")=="RUNNING":
                if not self._lease_valid(r):
                    r["status"]="LOCKED";r["task"]="Controlled stop";changed=True
                else:
                    r["x"]=(int(r.get("x",1))+1)%10
                    r["distance"]=int(r.get("distance",0))+1
                    r["battery"]=max(0,float(r.get("battery",100))-.15)
                    if r["battery"]<=0:r["status"]="AUTHORIZED";r["task"]="Battery empty"
                    changed=True
        if changed:self._save();self.refresh()
        self.after(2500,self._tick)
