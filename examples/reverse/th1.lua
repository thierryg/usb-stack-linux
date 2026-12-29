-- SPDX-License-Identifier: GPL-2.0-or-later
-- Wireshark/tshark dissector for the TH-1 thermo-hygrometer.
--
--   tshark -X lua_script:th1.lua -r capture.pcapng -Y th1
--   Wireshark: copy to the personal Lua plugin folder (Help > About > Folders)
--
-- Vendor-specific interfaces (class ff) have no dissector of their own: register
-- on that class for the interrupt endpoint and for the vendor control requests.

local p = Proto("th1", "TH-1 thermo-hygrometer")

local REQ = { [1] = "GET_INFO", [2] = "SET_PERIOD", [3] = "SET_LED" }
local f = p.fields
f.sync = ProtoField.uint8("th1.sync", "Sync", base.HEX)
f.seq  = ProtoField.uint8("th1.seq", "Sequence number")
f.temp = ProtoField.int16("th1.temp", "Temperature (0.01 C)")
f.hum  = ProtoField.uint16("th1.hum", "Humidity (0.01 %)")
f.led  = ProtoField.bool("th1.led", "LED", 8, nil, 0x01)
f.csum = ProtoField.uint8("th1.csum", "Checksum", base.HEX)
f.req  = ProtoField.uint8("th1.request", "Request", base.DEC, REQ)
f.val  = ProtoField.uint16("th1.value", "Value")
f.fw   = ProtoField.string("th1.firmware", "Firmware")
f.per  = ProtoField.uint16("th1.period", "Period (ms)")

local e_csum = ProtoExpert.new("th1.csum.bad", "Bad checksum",
                               expert.group.CHECKSUM, expert.severity.ERROR)
local e_len = ProtoExpert.new("th1.len.bad", "Unexpected report length",
                              expert.group.MALFORMED, expert.severity.ERROR)
p.experts = { e_csum, e_len }

local function report(buf, pinfo, tree)
    local t = tree:add(p, buf())
    pinfo.cols.protocol = "TH-1"
    if buf:len() ~= 8 then
        t:add_proto_expert_info(e_len)
        pinfo.cols.info = "Report, bad length " .. buf:len()
        return buf:len()
    end
    t:add(f.sync, buf(0, 1))
    t:add(f.seq, buf(1, 1))
    t:add_le(f.temp, buf(2, 2))
    t:add_le(f.hum, buf(4, 2))
    t:add(f.led, buf(6, 1))
    local c = t:add(f.csum, buf(7, 1))
    local x = 0
    for i = 0, 6 do x = bit.bxor(x, buf(i, 1):uint()) end
    if x ~= buf(7, 1):uint() then c:add_proto_expert_info(e_csum) end
    pinfo.cols.info = string.format("Report seq=%d %.2f C %.2f %%RH led=%d%s",
        buf(1, 1):uint(), buf(2, 2):le_int() / 100, buf(4, 2):le_uint() / 100,
        bit.band(buf(6, 1):uint(), 1), x ~= buf(7, 1):uint() and " [BAD CHECKSUM]" or "")
    return buf:len()
end

function p.dissector(buf, pinfo, tree)
    if buf:len() > 0 then return report(buf, pinfo, tree) end
    return 0
end

DissectorTable.get("usb.interrupt"):add(0xff, p)

-- Vendor control requests: a post-dissector reads the fields already decoded by
-- the USB dissector, which works whatever the class of the interface.
local ctl = Proto("th1ctl", "TH-1 control request")
local fr, fq = Field.new("usb.bmRequestType"), Field.new("usb.setup.bRequest")
local fv = Field.new("usb.setup.wValue")
function ctl.dissector(_, pinfo, tree)
    local rt, rq, v = fr(), fq(), fv()
    if not rt or not rq or not REQ[rq.value] then return end
    if rt.value ~= 0xc1 and rt.value ~= 0x41 then return end
    local t = tree:add(p)        -- under th1, so that the filter "th1" matches
    t:add(f.req, rq.value):set_generated()
    if v then t:add(f.val, v.value):set_generated() end
    pinfo.cols.protocol = "TH-1"
    pinfo.cols.info = REQ[rq.value] .. (rt.value == 0x41 and v and (" " .. v.value) or "")
end
register_postdissector(ctl)
