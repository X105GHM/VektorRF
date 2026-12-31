library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity tb_framer is end;
architecture test of tb_framer is
    component new_rx_control is
        port(clk, reset, clear, set_stb : in std_logic;
             set_addr : in std_logic_vector(7 downto 0);
             set_data : in std_logic_vector(31 downto 0);
             vita_time : in std_logic_vector(63 downto 0);
             run, eob : out std_logic;
             strobe, full : in std_logic;
             seqnum : in std_logic_vector(11 downto 0);
             sid : in std_logic_vector(31 downto 0);
             err_tdata : out std_logic_vector(63 downto 0);
             err_tlast, err_tvalid : out std_logic;
             err_tready : in std_logic;
             ibs_state : out std_logic_vector(3 downto 0);
             debug : out std_logic_vector(31 downto 0));
    end component;
    component new_rx_framer is
        generic (BASE : integer := 0; SAMPLE_FIFO_SIZE : integer := 10);
        port(clk, reset, clear, set_stb : in std_logic;
             set_addr : in std_logic_vector(7 downto 0);
             set_data : in std_logic_vector(31 downto 0);
             vita_time : in std_logic_vector(63 downto 0);
             strobe : in std_logic;
             sample : in std_logic_vector(31 downto 0);
             run, eob : in std_logic;
             full : out std_logic;
             seqnum : out std_logic_vector(11 downto 0);
             sid : out std_logic_vector(31 downto 0);
             o_tdata : out std_logic_vector(63 downto 0);
             o_tlast, o_tvalid : out std_logic;
             o_tready : in std_logic;
             debug : out std_logic_vector(31 downto 0));
    end component;
    signal clk, rst, run, iv, ov, last, full, valid, ready, eop, write_reg : std_logic := '0';
    signal din, data, value : std_logic_vector(31 downto 0);
    signal addr : std_logic_vector(7 downto 0);
    signal payload : std_logic_vector(63 downto 0);
    signal ticks : unsigned(63 downto 0) := (others=>'0');
    signal sid : std_logic_vector(31 downto 0);
    signal seq : std_logic_vector(11 downto 0);
    signal eob, err : std_logic;
begin
    clk <= not clk after 5 ns;
    dut: entity work.vrf_rx port map(clk,rst,run,x"56520104",std_logic_vector(ticks),
                                      iv,din,'1',ov,last,data);
    control: new_rx_control port map(clk,rst,'0',write_reg,addr,value,std_logic_vector(ticks),
                                     run,eob,ov,full,seq,sid,open,open,err,'1',open,open);
    framer: new_rx_framer generic map(BASE=>4, SAMPLE_FIFO_SIZE=>11)
        port map(clk,rst,'0',write_reg,addr,value,std_logic_vector(ticks),
                 ov,data,run,eob,full,seq,sid,payload,eop,valid,ready,open);
    process
        procedure check_capture(spp, groups : positive) is
        constant total : positive := groups*2054;
        constant packets : positive := (total+spp-1)/spp;
        type words is array(0 to total-1) of std_logic_vector(31 downto 0);
        variable cache : words;
        variable rx, tx, part, packet, length : natural := 0;
    begin
        rst <= '1';
        for i in 1 to 25 loop wait until rising_edge(clk); end loop;
        rst <= '0'; write_reg <= '1'; addr <= x"04"; value <= std_logic_vector(to_unsigned(spp,32));
        wait until rising_edge(clk);
        addr <= x"05"; value <= x"00000042";
        wait until rising_edge(clk);
        addr <= x"00"; value <= '1' & std_logic_vector(to_unsigned(total,31));
        wait until rising_edge(clk);
        addr <= x"01"; value <= x"00000000";
        wait until rising_edge(clk);
        addr <= x"02";
        wait until rising_edge(clk);
        write_reg <= '0';
        for cycle in 0 to 8192*groups+7000 loop
            wait until falling_edge(clk);
            ticks <= ticks+1;
            iv <= run;
            din <= x"40000000";
            if cycle mod 7=2 then ready <= '0'; else ready <= '1'; end if;
            wait until rising_edge(clk);
            assert err='0' report "RX command error" severity failure;
            if ov='1' then
                assert (last='1')=(tx mod 2054=2053) report "VRF1 boundary" severity failure;
                assert (eob='1')=(tx=total-1) report "RX end of burst mismatch" severity failure;
                assert full='0' report "UHD framer overflow" severity failure;
                cache(tx) := data; tx := tx+1;
            end if;
            if valid='1' and ready='1' then
                if part=0 then
                    assert payload(31 downto 0)=x"00000042" report "CHDR SID" severity failure;
                    assert unsigned(payload(59 downto 48))=packet report "CHDR sequence" severity failure;
                    assert (payload(60)='1')=(packet=packets-1) report "CHDR end of burst" severity failure;
                    length := to_integer(unsigned(payload(47 downto 32)));
                    assert length=16+4*minimum(spp,total-rx)
                        report "CHDR length " & integer'image(length) severity failure;
                elsif part>1 then
                    assert rx+1<tx and payload=(cache(rx) & cache(rx+1))
                        report "CHDR word order" severity failure;
                    rx := rx+2;
                end if;
                part := part+1;
                if eop='1' then
                    assert part*8=length report "CHDR boundary" severity failure;
                    packet := packet+1; part := 0;
                end if;
            end if;
        end loop;
        assert run='0' and tx=total and rx=tx and packet=packets severity failure;
        for i in 0 to groups-1 loop
            assert cache(i*2054)=x"31465256" and unsigned(cache(i*2054+2))=i severity failure;
        end loop;
        report integer'image(tx) & " words across " & integer'image(packet) & " CHDR packets";
        end procedure;
    begin
        check_capture(256,1);
        check_capture(2044,2);
        report "CHDR TEST COMPLETE";
        std.env.finish;
    end process;
end architecture;
