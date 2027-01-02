// @sylefeb, Silixel primitives
//

// silixel_oddr: double data rate output
module silixel_oddr(input C, input D0, input D1, output Q);
    reg q0 = 0;
    reg q1 = 0;
    always @(posedge C) begin
      q0 <= D0;
      q1 <= D1;
    end
    assign Q = C ? q0 : q1;
  endmodule
