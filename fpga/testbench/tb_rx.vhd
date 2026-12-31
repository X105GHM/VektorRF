library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use ieee.std_logic_textio.all;
use std.textio.all;
use work.dsp_pkg.all;

entity tb_rx is end;
architecture test of tb_rx is
    signal clk, rst, run, iv, ready, ov, last : std_logic := '0';
    signal mode, din, dout : std_logic_vector(31 downto 0) := (others=>'0');
    signal ticks : std_logic_vector(63 downto 0) := (others=>'0');
begin
    clk <= not clk after 5 ns;
    dut: entity work.vrf_rx port map(clk,rst,run,mode,ticks,iv,din,ready,ov,last,dout);

    process
        file stimulus : text open read_mode is "input.txt";
        file capture : text open write_mode is "output.txt";
        variable line_in, line_out : line;
        variable control, data, held : std_logic_vector(31 downto 0);
        variable count, stall, cycle, sent, words, packets, expected, gaps, drain : integer;
        variable stalled : boolean;
    begin
        rst <= '1'; wait until rising_edge(clk); rst <= '0';
        ready <= '1'; run <= '1'; iv <= '1'; din <= x"deadbeef";
        wait until rising_edge(clk);
        assert ov='1' and dout=x"deadbeef" and last='0' report "Raw bypass" severity failure;
        while not endfile(stimulus) loop
            readline(stimulus,line_in);
            hread(line_in,control); read(line_in,count); read(line_in,stall);
            read(line_in,expected); read(line_in,gaps);
            run <= '0'; mode <= control; iv <= '0'; ready <= '0';
            for i in 1 to 3 loop wait until rising_edge(clk); end loop;
            run <= '1'; cycle := 0; sent := 0; words := 0; packets := 0; stalled := false;
            drain := 0;
            while drain<2800 loop
                wait until falling_edge(clk);
                if sent<count and (gaps=0 or cycle mod 7 /= 4) then
                    readline(stimulus,line_in); hread(line_in,data); din <= data; iv <= '1';
                    ticks <= x"00000002" & std_logic_vector(to_unsigned(sent,32));
                    sent := sent+1;
                else
                    iv <= '0';
                    if sent=count then drain := drain+1; end if;
                end if;
                if cycle>=stall and cycle mod 11/=3 then ready <= '1'; else ready <= '0'; end if;
                wait until rising_edge(clk);
                if stalled then
                    assert ov='1' and dout=held report "Payload changed during stall" severity failure;
                end if;
                stalled := ov='1' and ready='0'; held := dout;
                if ov='1' and ready='1' then
                    assert not is_x(dout) report "Unknown data" severity failure;
                    assert (last='1')=(words=2053) report "Packet length" severity failure;
                    hwrite(line_out,dout); writeline(capture,line_out);
                    if last='1' then words := 0; packets := packets+1; else words := words+1; end if;
                end if;
                cycle := cycle+1;
            end loop;
            assert packets=expected and words=0 report "Wrong number of packets: " & integer'image(packets) severity failure;
            report "Checked " & integer'image(packets) & " packets, " & integer'image(sent) & " samples";
        end loop;
        report "VRF TEST COMPLETE";
        std.env.finish;
    end process;
end architecture;
