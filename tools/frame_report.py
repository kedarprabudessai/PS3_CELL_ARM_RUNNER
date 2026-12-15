"""Convert one guest PID's CellPerf log to CSV, using counter deltas."""
import argparse
import csv
import re
import sys
from pathlib import Path


def windows(lines):
    last = None
    for line in lines:
        if "CellPerf" not in line:
            continue
        if "Warm blocks" in line:
            last = None
            continue
        data = {key:int(value) for key,value in re.findall(r"(\w+)=([0-9]+)",line)}
        if not {"ms","ops","JIT","min","max","CPU","RSX","post","PCM","disabled"} <= data.keys():
            continue
        if not data["ms"]:
            continue
        coverage = ""
        if last and data["ops"] > last["ops"] and data["JIT"] >= last["JIT"]:
            coverage = round(100*(data["JIT"]-last["JIT"])/(data["ops"]-last["ops"]),3)
        last = data
        yield [line.partition(" I CellPerf")[0].strip(), data["ms"],round(30000/data["ms"],3),
               data["min"],data["max"],data["CPU"],data["RSX"],data["post"],coverage,
               data["PCM"],data["disabled"]]


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("log",type=Path)
    args=parser.parse_args()
    out=csv.writer(sys.stdout)
    out.writerow(["log time and PID/TID","30 frames ms","posted fps","min ms","max ms","PPU ms",
                  "RSX ms","post ms","JIT percent","nonzero audio blocks cumulative","JIT disabled"])
    out.writerows(windows(args.log.read_text().splitlines()))
