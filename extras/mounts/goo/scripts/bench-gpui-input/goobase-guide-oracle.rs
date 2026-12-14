// Prints results from the actual pinned GPUI Base APIs for the Goobase guide tests.
use gpui_base::{History, UndoHistory, plot::scale::{Scale, ScaleBand, ScaleLinear, ScalePoint}};

fn main() {
    let mut nav = History::new();
    for page in ["A", "B", "C"] { nav.push(page); }
    for action in ["initial","Back","Back","Back","Forward","Visit B","Visit C","Back","Visit A","Forward"] {
        match action {
            "Back" => { nav.back(); }
            "Forward" => { nav.forward(); }
            "Visit B" => nav.push("B"), "Visit C" => nav.push("C"), "Visit A" => nav.push("A"),
            _ => {}
        }
        println!("trail|{action}|{}|{}|{}",nav.entries().copied().collect::<Vec<_>>().join("/"),
                 nav.can_back(),nav.can_forward());
    }
    let mut history = UndoHistory::new();
    let mut position = 0;
    for (action, updates) in [("drag", &[10,20][..]), ("drag", &[50][..]), ("undo", &[]), ("undo", &[]),
                              ("redo", &[]), ("drag", &[75,20][..]), ("undo", &[]), ("redo", &[]), ("redo", &[])] {
        if action=="drag" {
            for (i, next) in updates.iter().copied().enumerate() {
                // The first change starts a new group, then pointer motion appends to it.
                if i==1 { history.start_grouping(); }
                history.push((position,next)); position=next;
            }
            history.end_grouping();
        } else if action=="undo" {
            for (before,_) in history.undo().into_iter().flatten() { position=before; }
        } else {
            for (_,after) in history.redo().into_iter().flatten() { position=after; }
        }
        println!("edit|{action}|{}|{position}|{}|{}",updates.iter().map(i32::to_string).collect::<Vec<_>>().join(","),
                 history.can_undo(),history.can_redo());
    }
    let mut capped=History::new();
    for i in 0..1005 { capped.push(i); }
    println!("cap|{}|{}", capped.entries().len(), capped.entries().next().unwrap());
    let values = [24.,39.,33.,52.,41.,65.,57.,80.,68.,84.,76.,90.];
    let y=ScaleLinear::new([0f32,100.],[155.,0.]);
    for width in [1., 171., 440.] {
        let band=ScaleBand::new(0..values.len(),[0.,width]).padding_inner(0.32);
        let point=ScalePoint::new(0..values.len(),[0.,width]);
        for (i,value) in values.iter().enumerate() {
            println!("mark|{width}|{i}|{}|{}|{}|{}",point.tick(&i).unwrap(),band.tick(&i).unwrap(),
                     band.band_width(),y.tick(value).unwrap());
        }
        for sample in 0..=256 {
            let x=width*sample as f32/256.;
            println!("hover|{width}|{x}|{}|{}",point.nearest_index(x),band.nearest_index(x));
        }
    }
}
