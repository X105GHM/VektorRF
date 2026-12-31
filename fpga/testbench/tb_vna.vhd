library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
entity tb_vna is end;
architecture test of tb_vna is
    signal clk,rst,ce,mode,permit,link,arm,kick,over,gate,done,fault : std_logic := '0';
    signal level : unsigned(15 downto 0) := to_unsigned(512,16);
    signal i,q,ai,aq,bi,bq : signed(15 downto 0) := (others=>'0');
    signal ar,aj,br,bj : signed(39 downto 0);
begin
    clk<=not clk after 5 ns;
    uut: entity work.vna_point generic map(16,6) port map(
        clk,rst,ce,mode,permit,link,arm,kick,over,level,ai,aq,bi,bq,gate,done,fault,i,q,ar,aj,br,bj);
    process
        procedure step is
        begin wait until rising_edge(clk); wait for 1 ns; end;
        procedure start is
        begin
            arm<='0'; kick<='0'; step;
            arm<='1'; kick<='1'; step;
        end;
        procedure off is
        begin assert gate='0' and i=0 and q=0 and done='0' severity failure; end;
    begin
        rst<='1'; step; off; rst<='0';
        start; off;
        mode<='1'; permit<='1'; link<='1'; step; off;
        level<=to_unsigned(1025,16); start; off;
        level<=to_unsigned(512,16); start;
        assert gate='1' severity failure;
        for t in 1 to 6 loop step; end loop; off;
        assert fault='1' report "stuck heartbeat" severity failure;
        for test in 0 to 4 loop
            start; assert gate='1' severity failure;
            case test is
                when 0 => permit<='0';
                when 1 => mode<='0';
                when 2 => link<='0';
                when 3 => over<='1';
                when others => ai<=to_signed(-32768,16);
            end case;
            step; off; assert fault='1' severity failure;
            permit<='1'; mode<='1'; link<='1'; over<='0'; ai<=(others=>'0'); step; off;
        end loop;
        start;
        for t in 1 to 64 loop kick<=not kick; step; end loop;
        off; assert fault='1' report "missing sample clock enable" severity failure;
        start; ce<='1';
        for t in 0 to 15 loop
            assert gate='1' and abs(to_integer(i))+abs(to_integer(q))=512 severity failure;
            kick<=not kick;
            ai<=i; aq<=q;
            bi<=shift_right(i,1)+shift_right(q,2);
            bq<=shift_right(q,1)-shift_right(i,2);
            step;
        end loop;
        assert gate='0' and done='1' and fault='0' severity failure;
        assert ar=8192 and aj=0 and br=4096 and bj=-2048 report "complex correlation" severity failure;
        step; off;
        report "VNA TEST COMPLETE";
        std.env.finish;
    end process;
end architecture;
