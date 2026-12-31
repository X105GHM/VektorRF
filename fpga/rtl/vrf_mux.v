// RX0 stream transport. A run starts on a group boundary, in the radio clock domain.
// Mixed mode requires a DDC divisor >= 2. One group of raw sc16 words is followed
// by its unmodified VRF1 packet. The FFT pipeline keeps accepting fresh samples.
module vrf_mux(
    input wire clk, rst, running,
    input wire [31:0] mode_i, input wire [63:0] ticks,
    input wire valid_i, input wire [31:0] data_i,
    output wire valid_o, output wire [31:0] data_o
);
    reg mixed = 0;
    reg half_rate = 0;
    always @(posedge clk) begin
        if (rst) begin
            mixed <= 0;
            half_rate <= 0;
        end else if (!running) begin
            mixed <= (mode_i & 32'hfffffffa) == 32'h56520108;
            half_rate <= mode_i[0];
        end
    end
    wire [31:0] mode = ((mode_i & 32'hfffffffa) == 32'h56520108)
        ? (mode_i & 32'hfffffff7) : mode_i;
    wire fft_valid, fft_last;
    wire [31:0] fft_word;
    reg packet = 0, sending = 0;
    vrf_rx vrf (.clk(clk), .rst(rst), .running(running), .mode_i(mode),
        .ticks(ticks), .valid_i(valid_i), .data_i(data_i),
        .ready_i(!mixed || (packet && !sending)), .valid_o(fft_valid), .last_o(fft_last), .data_o(fft_word));

    // The DDC produces at most one word every two clocks. During the FFT tail
    // and transmission of 2054 words, fewer than 3200 raw samples accumulate.
    (* ram_style="block" *) reg [31:0] fifo [0:4095];
    reg [12:0] wr=0, rd=0;
    reg [13:0] index=0;
    reg fault=0;
    reg [31:0] sample;
    wire pop = !packet && wr!=rd;
    wire full = (wr[12]!=rd[12]) && (wr[11:0]==rd[11:0]);
    always @(posedge clk) begin
        if (rst || !running || !mixed) begin
            wr<=0; rd<=0; index<=0; packet<=0; fault<=0; sending<=0;
        end else begin
            if (valid_i && full) fault<=1;
            if (valid_i) wr<=wr+1'b1;
            sending<=pop;
            if (pop) begin
                rd<=rd+1'b1;
                index<=index+1'b1;
                if (index==(half_rate ? 14'd16383 : 14'd8191)) begin
                    index<=0;
                    packet<=1;
                end
            end
            if (packet && fft_last) packet<=0;
        end
    end
    always @(posedge clk) begin
        if (valid_i && mixed && running) fifo[wr[11:0]]<=data_i;
        if (pop) sample<=fifo[rd[11:0]];
    end
    // In mixed mode the last IQ word leaves one clock after pop. Do not
    // acknowledge the first spectrum word until that cycle has elapsed.
    assign valid_o=mixed ? running && !fault && (sending || (packet && fft_valid)) : fft_valid;
    assign data_o=(mixed && sending) ? sample : fft_word;
endmodule
