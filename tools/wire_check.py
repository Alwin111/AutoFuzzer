#!/usr/bin/env python3
"""ESP32 <-> Nucleo-F446RE wire continuity check (CONFIG_VERIFIED-level evidence only).
Needs firmware/tools/wiretest on the ESP32 and the ST-LINK on the Nucleo (read-only IDR reads,
plus temporary MODER/ODR writes on PA6 and PC10 to drive the Nucleo->ESP32 lines).
Usage: wire_check.py [--port /dev/ttyUSB0] [--out DIR]"""
import argparse, json, re, socket, subprocess, sys, time
import serial

# esp gpio -> (nucleo pin label, gpio port base, bit, direction ESP->NUC / NUC->ESP, interface)
ESP_TO_NUC = [(23,"PA7",0x40020000,7,"SPI MOSI"),(18,"PA5",0x40020000,5,"SPI SCK"),(5,"PB6",0x40020400,6,"SPI CS"),
              (17,"PC11",0x40020800,11,"UART ESP-TX -> Nucleo RX"),(21,"PB9",0x40020400,9,"I2C SDA (D14)"),
              (22,"PB8",0x40020400,8,"I2C SCL (D15)")]
NUC_TO_ESP = [(19,"PA6",0x40020000,6,"SPI MISO"),(16,"PC10",0x40020800,10,"UART Nucleo-TX -> ESP RX")]
ALLNUC = {(b,bit):lab for _,lab,b,bit,_ in ESP_TO_NUC+NUC_TO_ESP}

class Ocd:
    def __init__(s):
        s.p = subprocess.Popen(["openocd","-f","interface/stlink.cfg","-c","transport select hla_swd","-f","target/stm32f4x.cfg",
                                "-c","adapter speed 480","-c","init"],stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
        for _ in range(40):
            try: s.s=socket.create_connection(("127.0.0.1",6666),timeout=5); break
            except OSError: time.sleep(0.25)
        else: raise SystemExit("openocd tcl port not reachable")
    def cmd(s,c):
        s.s.sendall(c.encode()+b"\x1a"); buf=b""
        while not buf.endswith(b"\x1a"):
            d=s.s.recv(4096)
            if not d: break
            buf+=d
        return buf[:-1].decode(errors="replace")
    def rd(s,a):
        return int(s.cmd("read_memory 0x%08x 32 1"%a).split()[0],16)
    def wr(s,a,v): s.cmd("mww 0x%08x 0x%08x"%(a,v))
    def close(s):
        try: s.cmd("reset run"); s.cmd("shutdown")
        except Exception: pass
        s.p.terminate()

def main():
    ap=argparse.ArgumentParser(); ap.add_argument("--port",default="/dev/ttyUSB0"); ap.add_argument("--out",default="results/test_evidence/WIRE-01")
    a=ap.parse_args()
    import os; os.makedirs(a.out,exist_ok=True)
    ser=serial.Serial(a.port,115200,timeout=1); ser.dtr=False; ser.rts=True; time.sleep(0.1); ser.rts=False; time.sleep(3.0); ser.reset_input_buffer()
    def esp(c):
        ser.write((c+"\n").encode()); time.sleep(0.15)
        return [l.decode(errors="replace").strip() for l in ser.readlines()]
    ocd=Ocd(); res=[]
    try:
        # ---- ESP32 -> Nucleo: pull one ESP pin low, see which Nucleo input pins fall
        base={k:(ocd.rd(k[0]+0x10)>>k[1])&1 for k in ALLNUC}
        for g,lab,port,bit,name in ESP_TO_NUC:
            esp("L %d"%g); time.sleep(0.05)
            now={k:(ocd.rd(k[0]+0x10)>>k[1])&1 for k in ALLNUC}
            esp("Z"); time.sleep(0.05)
            idle={k:(ocd.rd(k[0]+0x10)>>k[1])&1 for k in ALLNUC}
            fell=[ALLNUC[k] for k in ALLNUC if idle[k]==1 and now[k]==0 and (k[0],k[1])!=(0x40020000,6)]
            ok = lab in fell and fell==[lab]
            res.append(dict(dir="ESP->NUC",esp_gpio=g,nucleo=lab,name=name,idle_high=bool(idle[(port,bit)]),
                            pulled_low_seen=(lab in fell),others_fell=[x for x in fell if x!=lab],result="PASS" if ok else "FAIL"))
        # ---- Nucleo -> ESP32: drive the Nucleo pin via SWD, read ESP32 levels
        for g,lab,port,bit,name in NUC_TO_ESP:
            moder=ocd.rd(port); odr=ocd.rd(port+0x14); seen={}
            try:
                ocd.wr(port,(moder & ~(3<<(2*bit))) | (1<<(2*bit)))
                for lvl in (0,1):
                    ocd.wr(port+0x14,(odr & ~(1<<bit)) | (lvl<<bit)); time.sleep(0.05)
                    r=[l for l in esp("R") if l.startswith("R ")]
                    seen[lvl]=int(re.search(r" %d=(\d)"%g,r[-1]).group(1)) if r else None
            finally:
                ocd.wr(port+0x14,odr); ocd.wr(port,moder)
            ok = seen.get(0)==0 and seen.get(1)==1
            res.append(dict(dir="NUC->ESP",esp_gpio=g,nucleo=lab,name=name,esp_read_when_nucleo_low=seen.get(0),
                            esp_read_when_nucleo_high=seen.get(1),result="PASS" if ok else "FAIL"))
        # ---- idle line levels (stuck-line check)
        esp("Z"); idle={ALLNUC[k]:(ocd.rd(k[0]+0x10)>>k[1])&1 for k in ALLNUC}
    finally:
        ocd.close(); esp("Z")
    out=dict(tool="wire_check.py",evidence_level="CONFIG_VERIFIED",utc=time.strftime("%Y-%m-%dT%H:%M:%SZ",time.gmtime()),
             results=res,nucleo_idle_levels_all_released=idle)
    json.dump(out,open(a.out+"/wire_check.json","w"),indent=1)
    for r in res: print("%-9s GPIO%-2d <-> %-4s %-28s %s"%(r["dir"],r["esp_gpio"],r["nucleo"],r["name"],r["result"]), {k:v for k,v in r.items() if k in("others_fell","esp_read_when_nucleo_low","esp_read_when_nucleo_high","idle_high")})
    print("idle levels:",idle)
    return 0 if all(r["result"]=="PASS" for r in res) else 1
sys.exit(main())
