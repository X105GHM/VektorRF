// Verify unbroken IQ order, alignment and spectrum framing for RX0 mixed mode.
`timescale 1ns/1ps
module tb_mux;
    reg clk=0, rst=1, run=0, valid=0;
    reg [63:0] ticks=0;
    reg [31:0] mode=0, data=0;
    wire out_valid;
    wire [31:0] word;
    always #5 clk=~clk;
    always @(posedge clk) ticks<=ticks+1;
    vrf_mux dut(clk,rst,run,mode,ticks,valid,data,out_valid,word);
    integer group, offset, count, divider, sample, seq, waitclocks;
    reg [63:0] start;
    task automatic checkrun(input integer flags,input integer dec);
    begin
        mode=32'h56520108|flags;
        divider=dec;
        count=(flags&1)?16384:8192;
        sample=0; group=0; offset=0; waitclocks=0;
        repeat (12) @(negedge clk);
        run=1; start=ticks;
        while (group<4) begin
            valid=(waitclocks%divider)==0;
            data=sample ^ 32'hca5a5a55;
            if (valid) sample=sample+1;
            waitclocks=waitclocks+1;
            if (waitclocks>divider*count*6) $fatal(1,"mux timeout");
            @(negedge clk);
            if (out_valid) begin
                if (offset<count) begin
                    if (word!==((group*count+offset)^32'hca5a5a55))
                        $fatal(1,"IQ group %d offset %d data %x",group,offset,word);
                end else begin
                    case(offset-count)
                        0: if (word!==32'h31465256) $fatal(1,"magic");
                        1: if (word!==(32'h010a0800|flags)) $fatal(1,"format");
                        2: if (word!==group) $fatal(1,"sequence");
                        3: if (word!==(start[31:0]+group*count*divider)) $fatal(1,"time");
                        4,5: if (word!==0) $fatal(1,"loss");
                        default: if ((offset-count)%2 && word[31:16]!==0) $fatal(1,"power");
                    endcase
                end
                offset=offset+1;
                if (offset==count+2054) begin offset=0; group=group+1; end
            end
        end
        run=0; valid=0;
    end
    endtask
    initial begin
        repeat (10) @(negedge clk);
        rst=0;
        checkrun(0,2); checkrun(1,2); checkrun(4,4); checkrun(5,6);
        mode=0;
        repeat (10) @(negedge clk);
        run=1; valid=1; data=32'hdeadbeef;
        @(negedge clk);
        if (!out_valid || word!==data) $fatal(1,"bypass");
        $display("MUX TEST COMPLETE");
        $finish;
    end
endmodule
